// The films that the engine plays with the figures of a level. See "Films" in docs/FORMATS.md.
// Orig: EvilTwin.exe 0x0045BF00 (start), 0x0045BE40 (one step), 0x0045BDE0 (tools),
// 0x00459190 (is an event due?), 0x0045BFC0 (stop), 0x0045C040 (cut)
#include <algorithm>
#include <cmath>
#include <cstring>

#include "game/logic.h"

namespace et {
using original::Film;
using original::fourcc;
namespace {
using Type = original::LogicObject::Type;
constexpr float kLongest = 45, kQuiet = 6;    // seconds an event may wait for a walk, and with nothing going on; own values
constexpr float kFilmStep = 35;              // cm; own value: higher is no floor but something above his feet
constexpr float kFilmFall = 1700;            // cm/s, as fast as he falls in the game
constexpr float kNoText = 2;                  // seconds for a line of which nothing is known; own value
Vec3 flat(Vec3 v) { return {v.x, v.y, 0}; }
Vec3 place(const Mat4& m) { return {m.m[3][0], m.m[3][1], m.m[3][2]}; }
// Films move a figure by its `user` matrix: what its clips or its own matrix do comes on top of
// that, such as the size of the tentacles in the intro. Orig: EvilTwin.exe 0x00420540, 0x00450610
void put(original::Scene& scene, int node, const Mat4& user) {
    original::SceneNode& n = scene.nodes[std::size_t(node)];
    n.takeUser();
    n.user = user;
    n.animated = true;
}
const Mat4& userOf(const original::SceneNode& n) { return n.hasUser ? n.user : n.local; }
}  // namespace

struct Logic::Show {
    struct Tool {
        bool active = false, paused = false, ended = false;  // ended: in its last step
        bool worked = false;                                 // in this step
        int clip = -1, segment = 0;
        float time = 0, before = 0, length = 0;
        int index = 0, now = -1, over = -1;  // what comes next, is said and was finished last (from 0)
        std::vector<Line> lines;   // the same, written
        bool voiced = false;
        int speech = 0;  // see Logic::say
        int next = -1, goal = -1, reached = -1;  // milestones
        float weight = 0, falling = 0;            // its own gravity and speed downwards, cm
        float leg = 0, speed = 0;                // seconds on the way to `next`; cm/s
        bool turning = false;
        Vec3 wanted;
    };
    struct Actor {
        enum Who { Nobody, Hero, Person, Boss, Node, Camera } who = Nobody;
        int index = -1, node = -1;
        Vec3 position, direction{0, 1, 0};
        bool moved = false, turned = false, hidden = false;
        Mat4 rest = Mat4::identity();  // the turn it had, if nothing turns it
    };
    int object = -1;
    const Film* film = nullptr;
    int event = 0;
    float time = 0, waited = 0, quiet = 0;
    bool stopped = false, over = false, cutting = false;
    std::vector<Tool> tools;
    std::vector<Actor> actors;
    // Per event its conditions, as they were when their tool was last at work: what is over
    // before the event has its turn still counts. Orig: 0x00459BA0
    std::vector<std::vector<bool>> held;
    int zoomTool = -1;
    float zoomFrom = 0, zoomTo = 0, zoomTime = 0, zoomLength = 0;
    struct Behind { std::size_t tool; int index, speech; };
    std::vector<Behind> behind;  // sounds of a tool that spoke on: they are heard to their end
    std::optional<Vec3> heroStart;
    void to(int e) {
        event = e;
        waited = quiet = 0;
    }
};

int Logic::nodeOf(const original::Scene& scene, Film::Link l) const {
    const auto i = data_.ids.find(l.uid);
    return i == data_.ids.end() ? -1 : scene.findAttached(i->second);
}
bool Logic::isHero(Film::Link l) const { return l.uid && !data_.ids.contains(l.uid) && heroIds_.contains(l.uid); }

void Logic::startFilm(original::Scene& scene, int object, const Film& film, const LogicInput* in) {
    auto f = std::make_shared<Show>();
    f->object = object;
    f->film = &film;
    f->tools.resize(film.tools.size());
    for (std::size_t t = 0; t < film.tools.size(); ++t)
        if (const auto c = filmClips_.find(film.tools[t].target.uid); film.tools[t].kind == Film::Kind::Clip && c != filmClips_.end()) f->tools[t].clip = c->second;
    for (const Film::Player& p : film.players) {
        Show::Actor a;
        a.node = nodeOf(scene, p.object);
        if (isHero(p.object) && std::memcmp(&p.object.tag, "CCA", 3) != 0) {  // his camera is not he himself
            a.who = Show::Actor::Hero;
            if (in) { a.position = in->feet; a.direction = in->look; f->heroStart = in->feet; }
        } else if (a.node >= 0) {
            const Mat4& m = userOf(scene.nodes[std::size_t(a.node)]);
            a.who = Show::Actor::Node;
            a.position = place(scene.nodes[std::size_t(a.node)].world);  // the points of its paths are in the scene
            a.direction = -Vec3{m.m[1][0], m.m[1][1], m.m[1][2]};  // they look along -Y
            a.rest = m;
            for (std::size_t i = 0; i < characters.size(); ++i)
                if (characters[i].root() == a.node) { a.who = Show::Actor::Person; a.index = int(i); }
            for (std::size_t i = 0; i < bosses.size(); ++i)
                if (bosses[i]->root() == a.node) { a.who = Show::Actor::Boss; a.index = int(i); }
            if (std::memcmp(&p.object.tag, "CCA", 3) == 0) {
                a.who = Show::Actor::Camera;
                a.direction = -Vec3{m.m[2][0], m.m[2][1], m.m[2][2]};  // cameras look along -Z
            } else {
                a.direction = flat(a.direction);
            }
            a.direction = length(a.direction) > 1e-4f ? normalize(a.direction) : Vec3{0, 1, 0};
        }
        f->actors.push_back(a);
    }
    for (const Film::Event& e : film.events) f->held.emplace_back(e.conditions.size(), false);
    f->to(film.cut == 0 ? 1 : 0);
    shows_.push_back(std::move(f));
}

bool Logic::filmed(int node) const {
    if (node < 0) return false;
    for (const auto& f : shows_)
        for (const Show::Actor& a : f->actors)
            if (a.node == node && (a.who == Show::Actor::Person || a.who == Show::Actor::Boss)) return true;
    return false;
}

// ---- What it can do ----
void Logic::filmAct(original::Scene& scene, Show& f, const Film::Signal& a, const LogicInput* in) {
    using K = Film::Kind;
    if (a.tool < 0) {
        if (a.op == 1) f.stopped = true;
        return;
    }
    const Film::Tool& t = f.film->tools[std::size_t(a.tool)];
    Show::Tool& s = f.tools[std::size_t(a.tool)];
    Show::Actor& actor = f.actors[std::size_t(t.player)];
    const auto node = [&] { return nodeOf(scene, t.target); };
    const auto speak = [&](int index) {
        if (index < 0 || index >= int(t.voices.size()) || f.cutting) return;
        const std::string& key = t.voices[std::size_t(index)];
        const int was = s.now;
        s.index = s.now = index;
        s.over = -1;
        s.lines = written ? written(key) : std::vector<Line>{};
        // Only the same line starts over; another one goes on beneath the new one. Orig: 0x00457300
        if (s.active && s.voiced) f.behind.push_back({std::size_t(a.tool), was, s.speech});
        std::erase_if(f.behind, [&](const Show::Behind& b) {
            if (b.tool != std::size_t(a.tool) || b.index != index) return false;
            if (hush) hush(b.speech);
            return true;
        });
        s.speech = ++speeches_;
        const float heard = say ? say(key, s.speech) : 0;
        s.voiced = heard > 0;
        s.length = heard;
        float read = 0;
        for (const Line& l : s.lines) read += l.seconds;
        if (!s.voiced) s.length = read > 0 ? read : kNoText;
        else if (read > 0)
            for (Line& l : s.lines) l.seconds *= heard / read;
        s.time = s.before = 0;
        s.active = true;
        if (FacePlayer* who = face(t.faces.size() > std::size_t(index) ? t.faces[std::size_t(index)] : 0))
            if (auto l = lips ? lips(key) : std::nullopt) who->speak(std::move(*l));
    };
    const auto silence = [&] {
        if (s.now >= 0 && s.now < int(t.faces.size()))
            if (FacePlayer* who = face(t.faces[std::size_t(s.now)])) who->hush();
    };
    const auto point = [&](int n) { return n >= 0 && n < int(t.path.size()) && t.path[std::size_t(n)].known; };
    const auto go = [&](int n, int goal) {  // Orig: 0x004510A0
        if (n < 1 || !point(n)) return;
        const bool fresh = s.next < 0 || n < 2;
        if (fresh) s.reached = 0;
        s.speed = t.path[fresh ? 0 : std::size_t(n - 1)].speed;
        s.next = n;
        s.goal = goal;
        s.leg = 0;
        s.paused = false;
    };
    switch (t.kind) {
        case K::Clip:
            if (s.clip < 0) break;
            if (a.op == 1) { stop(s.clip); s.active = false; }
            else if (a.op == 0 || a.op == 2 || a.op == 3) {
                original::Clip& c = clips_[std::size_t(s.clip)].clip;
                int segment = a.op == 2 ? int(a.value) : 0;
                if (segment < 1 || segment >= int(c.segments.size())) segment = c.backwards ? int(c.segments.size()) - 1 : 0;  // Orig: 0x00458350
                if (a.op == 3 && !c.segments.empty()) {
                    original::Clip::Segment g = c.segments[0];
                    g.start = std::min(a.number[0], a.number[1]);
                    g.length = std::fabs(a.number[1] - a.number[0]);
                    g.loop = false;
                    g.stop = g.reset = true;
                    int& extra = clips_[std::size_t(s.clip)].extra;  // always the same one: films wait for its number
                    if (extra < 0) {
                        extra = int(c.segments.size());
                        c.segments.push_back(g);
                    } else c.segments[std::size_t(extra)] = g;
                    segment = extra;
                }
                play(s.clip, segment);
                s.segment = segment;
                s.active = true;
            }
            break;
        case K::Camera:
            if (const int n = node(); n >= 0) {
                if (a.op == 0) { filmCamera_ = n; filmFov_ = scene.nodes[std::size_t(n)].fov; f.zoomTool = -1; }
                else if (a.op == 1 && filmCamera_ == n) filmCamera_ = -1;
                else if (a.op == 2 && in && in->view) {
                    Mat4 m = *in->view;
                    for (int k = 0; k < 3; ++k) m.m[2][k] = -m.m[2][k];
                    original::SceneNode& c = scene.nodes[std::size_t(n)];
                    c.takeUser();
                    if (c.parent >= 0) m = m * affineInverse(scene.nodes[std::size_t(c.parent)].world);
                    put(scene, n, m * affineInverse(c.local));
                }
                else if (a.op == 3) {  // Orig: 0x00457AE0
                    f.zoomTool = a.tool;
                    f.zoomFrom = filmCamera_ == n && filmFov_ > 0 ? filmFov_ : scene.nodes[std::size_t(n)].fov;
                    f.zoomTo = a.number[0] * kPi / 180;
                    f.zoomLength = a.number[1];
                    f.zoomTime = 0;
                }
            }
            break;
        case K::Speech:
            if (a.op == 0) speak(int(a.value) - 1);
            else if (a.op == 1 && s.active) { s.active = false; silence(); if (hush) hush(s.speech); }
            else if (a.op == 4) speak(s.index);
            else if (a.op == 5) s.index = 0;
            break;
        case K::Timer:
            s.active = a.op == 0;
            s.time = s.before = 0;
            break;
        case K::Movement:
            switch (a.op) {
                case 2: {
                    std::optional<Vec3> to;
                    if (isHero(a.object)) {
                        for (const Show::Actor& h : f.actors)
                            if (h.who == Show::Actor::Hero) to = h.position;
                        if (!to && in) to = in->feet;
                    } else if (const int n = nodeOf(scene, a.object); n >= 0) {
                        to = place(userOf(scene.nodes[std::size_t(n)]));
                        for (const Show::Actor& h : f.actors)
                            if (h.node == n) to = h.position;
                    }
                    if (!to) break;
                    const Vec3 way = actor.who == Show::Actor::Camera ? *to - actor.position : flat(*to - actor.position);
                    if (length(way) < 1) break;
                    s.wanted = normalize(way);
                    s.turning = true;
                    break;
                }
                case 5: go(1, -1); break;
                case 6: s.next = -1; break;
                case 7: go(int(a.value), int(a.value)); break;
                case 8: if (s.next >= 0) go(s.next, s.goal); break;
                case 9: s.paused = true; break;
                case 10:
                    if (!point(int(a.value))) break;
                    actor.position = t.path[std::size_t(a.value)].position;
                    actor.moved = true;
                    s.reached = int(a.value);
                    s.next = point(s.reached + 1) ? s.reached + 1 : -1;  // for "Move Resume"
                    s.goal = -1;
                    s.paused = true;
                    break;
                case 12:  // its own gravity, cm/s2. Orig: 0x00453BE0
                    s.weight = float(std::int32_t(a.value));
                    if (s.weight == 0) s.falling = 0;
                    break;
                case 11:
                    if (a.value >= t.directions.size()) break;
                    if (const Vec3 d = actor.who == Show::Actor::Camera ? t.directions[a.value] : flat(t.directions[a.value]); length(d) > 1e-3f) {
                        actor.direction = normalize(d);
                        actor.turned = true;
                        s.turning = false;
                    }
                    break;
                case 13:  // along the path from there on. Orig: 0x00453A40
                    if (!point(int(a.value))) break;
                    s.next = int(a.value);
                    go(int(a.value), -1);
                    break;
                default: break;  // 0, 1: physics on and off; 3, 4 do nothing; 12: weight
            }
            break;
        case K::Body:
            if (a.op == 0 || a.op == 1 || a.op == 6 || a.op == 7) {
                const bool on = a.op == 0 || a.op == 6;
                if (t.target.uid == f.film->players[std::size_t(t.player)].object.uid || t.name.starts_with("PCyp.mvt")) actor.hidden = !on;
                const int part = node();  // the player as a whole, or only what is in the hand
                if (part < 0) break;
                if (a.op < 2) subtree(scene, part, [&](std::size_t n) { visible[n] = on && !scene.nodes[n].name.starts_with("B.ombre"); });
                else visible[std::size_t(part)] = on;
            } else if ((a.op == 2 || a.op == 3) && node() >= 0) {
                subtree(scene, node(), [&](std::size_t n) { solid[n] = a.op == 2; });
            } else if (a.op == 4 && a.object.uid) {
                gaze(scene, t, a.object);
            } else if (a.op == 5) {
                for (Gaze& g : gazes_)
                    if (g.head.uid == t.target.uid) g.looking = false;
            }
            break;
        case K::Effect:
            if (const auto id = data_.ids.find(t.target.uid); id != data_.ids.end()) {
                Particles& p = particles.find(id->second) >= 0 ? particles : screenParticles;
                if (const int g = p.find(id->second); g >= 0) {
                    if (a.op == 0) p.on(g);
                    else if (a.op == 1 || a.op == 2) p.off(g);
                    else if (a.op == 3) p.burst(g);
                    else if (a.op == 4 || a.op == 5) p.suspend(g, a.op == 4);
                }
            }
            break;
        case K::Light:
            if (a.op == 2) {  // to another strength, in so many seconds. Orig: EvilTwin.exe 0x00452780, 0x00452830 (one step)
                for (original::SceneLight& l : scene.lamps) {
                    if (l.node < 0 || l.node != node()) continue;
                    // The time is in the file as what it is more than the strength.
                    const float seconds = f.cutting ? 0 : a.number[0] + a.number[1];
                    s.active = seconds > 1e-4f;
                    s.wanted.x = a.number[0];
                    if (s.active) s.speed = (a.number[0] - l.strength) / seconds;
                    else l.strength = a.number[0];
                }
            } else if (const int n = node(); n >= 0)
                for (std::size_t o = 0; o < state_.size(); ++o)
                    if (data_.objects[o].type == Type::Lamp && state_[o].lamp >= 0 && scene.lamps[std::size_t(state_[o].lamp)].node == n) switchLamp(scene, int(o), a.op == 0);
            break;
        case K::Sound:
            if (a.op == 5) s.index = 0;
            else if (a.op == 1) for (const std::uint32_t id : t.sounds) soundRequests.push_back({SoundRequest::Stop, id});
            else if (a.op == 0 || a.op == 4) {
                const int i = a.op == 0 ? int(a.value) - 1 : s.index;
                if (i < 0 || i >= int(t.sounds.size()) || f.cutting) break;
                soundRequests.push_back({SoundRequest::Play, t.sounds[std::size_t(i)]});
                s.index = i + 1 < int(t.sounds.size()) ? i + 1 : 0;
            }
            break;
        case K::Pipe:  // "Pipe Write": tells the rules of the level how far it is
            state_[std::size_t(f.object)].value = int(a.value);
            changed(f.object);
            break;
        case K::Face:  // Orig: 0x00451F80, 0x00451FC0, 0x00451FD0
            if (FacePlayer* who = face(t.target.uid)) {
                if (a.op == 0) who->express(int(a.value) - 1);
                else who->blink(a.op == 1);
            }
            break;
        case K::Other: break;
    }
}
FacePlayer* Logic::face(std::uint32_t uid) {
    for (auto* faces : {&faces_, &heroFaces_})
        for (FacePlayer& f : *faces)
            if (uid && f.uid() == uid) return &f;
    return nullptr;
}
void Logic::poseFaces(original::Scene& scene) const {
    for (const FacePlayer& f : faces_) f.apply(scene);
}
void Logic::poseHeroFace(original::Scene& hero) const {
    for (const FacePlayer& f : heroFaces_) f.apply(hero);
}

// ---- Heads that look at something ----
// Orig: 0x004554A0 (look), 0x00455390 (no longer), 0x00455550 (which way), 0x00455710 (one step)
void Logic::gaze(original::Scene& scene, const Film::Tool& t, Film::Link at) {
    auto g = std::find_if(gazes_.begin(), gazes_.end(), [&](const Gaze& x) { return x.head.uid == t.target.uid; });
    if (g == gazes_.end()) {
        Gaze n;
        n.head = t.target;
        n.hero = isHero(t.target);
        n.node = nodeOf(scene, t.target);
        if (!n.hero && n.node < 0) return;
        g = gazes_.insert(g, n);
    }
    g->at = at;
    g->looking = true;
    g->speed = t.lookSpeed;
    g->limit = t.lookLimit;
}
bool Logic::turnHead(Gaze& g, original::Scene& scene, std::optional<Vec3> at, float dt) {
    original::SceneNode& n = scene.nodes[std::size_t(g.node)];
    if (!g.started || std::memcmp(&n.local, &g.turned, sizeof(Mat4)) != 0) g.posed = n.local;  // else nothing posed it since
    const auto row = [](const Mat4& m, int r) { return Vec3{m.m[r][0], m.m[r][1], m.m[r][2]}; };
    const Vec3 size{length(row(g.posed, 0)), length(row(g.posed, 1)), length(row(g.posed, 2))};
    if (std::min({size.x, size.y, size.z}) < 1e-6f) return false;
    const Vec3 ahead = -row(g.posed, 1) * (1 / size.y);  // faces look along -Y
    if (!std::exchange(g.started, true)) g.now = ahead;
    Vec3 wanted = ahead;
    if (g.looking && at) {
        const Vec3 there = n.parent >= 0 ? transformPoint(*at, affineInverse(scene.nodes[std::size_t(n.parent)].object())) : *at;
        if (const Vec3 d = there - place(g.posed); length(d) > 1e-3f) wanted = normalize(d);
    }
    if (dot(g.now, wanted) > 0.9999f) {
        if (!g.looking) {
            n.local = g.posed;
            return false;
        }
    } else if (dot(ahead, wanted) >= g.limit) {  // further aside than that it does not follow
        const Vec3 d = g.now + wanted * std::min(g.speed * dt, 10.0f);
        if (length(d) > 1e-4f) g.now = normalize(d);
    }
    const Vec3 side = cross(g.now, Vec3{0, 0, 1});
    if (length(side) > 1e-4f) {
        const Vec3 right = normalize(side), up = cross(right, g.now);
        const Vec3 rows[] = {-right * size.x, -g.now * size.y, up * size.z};
        for (int r = 0; r < 3; ++r)
            for (int k = 0; k < 3; ++k) n.local.m[r][k] = rows[r][k];
        n.animated = true;
    }
    g.turned = n.local;
    return true;
}
void Logic::turnHeads(original::Scene& scene, float dt) {
    scene.updateWorld();
    if (gazes_.empty()) return;
    std::erase_if(gazes_, [&](Gaze& g) {
        if (g.hero) return false;
        std::optional<Vec3> at;
        if (g.watches) at = heroEyes_;
        else if (const int n = nodeOf(scene, g.at); n >= 0) at = place(scene.nodes[std::size_t(n)].world);
        else if (const auto h = heroSpots_.find(g.at.uid); h != heroSpots_.end()) at = h->second;
        return !turnHead(g, scene, at, dt);
    });
    scene.updateWorld();
}
void Logic::turnHeroHead(original::Scene& hero, const Mat4& toLevel, const original::Scene& scene, float dt) {
    if (gazes_.empty()) return;
    const auto part = [&](Film::Link l) {
        const auto i = heroIds_.find(l.uid);
        return i == heroIds_.end() ? -1 : hero.findAttached(i->second);
    };
    const Mat4 toHero = affineInverse(toLevel);
    std::erase_if(gazes_, [&](Gaze& g) {
        if (!g.hero) {  // the others see him where he was in the last picture
            if (isHero(g.at))
                if (const int n = part(g.at); n >= 0) heroSpots_[g.at.uid] = transformPoint(place(hero.nodes[std::size_t(n)].world), toLevel);
            return false;
        }
        if (g.node < 0) g.node = part(g.head);
        if (g.node < 0) return true;
        std::optional<Vec3> at;
        if (const int n = nodeOf(scene, g.at); n >= 0) at = transformPoint(place(scene.nodes[std::size_t(n)].world), toHero);
        else if (const int own = part(g.at); own >= 0) at = place(hero.nodes[std::size_t(own)].world);
        return !turnHead(g, hero, at, dt);
    });
    hero.updateWorld();
}

bool Logic::filmHolds(const Show& f, const Film::Signal& c) const {
    using K = Film::Kind;
    if (c.tool < 0) {
        if (c.op == 0) return true;
        if (c.op == 1) return f.stopped;
        return f.time >= c.number[0];
    }
    const Film::Tool& t = f.film->tools[std::size_t(c.tool)];
    const Show::Tool& s = f.tools[std::size_t(c.tool)];
    switch (t.kind) {
        case K::Clip: {
            if (s.clip < 0) return true;  // not in these files
            const ClipRef& r = clips_[std::size_t(s.clip)];
            if (c.op == 1) {  // Orig: 0x004584F0
                if (r.track < 0) return s.ended;
                const Track& k = tracks_[std::size_t(r.track)];
                if (k.clip != s.clip) return s.ended;
                const auto [lo, hi] = std::minmax(k.swept[0], k.swept[1]);
                return s.ended || (c.number[0] >= lo && c.number[0] <= hi && s.active);
            }
            if (c.op == 2 && int(c.value) != s.segment && !(s.segment == 0 && int(c.value) >= int(r.clip.segments.size())) &&
                !(s.segment == r.extra && int(c.value) + 1 >= r.extra)) return false;  // the piece made by the film itself; some count one less
            return s.ended;
        }
        case K::Speech:
            if (c.op == 1) return s.active && (c.type == 0 || s.now == int(c.value) - 1);
            if (c.op == 2) return s.over >= 0 && (c.type == 0 || s.over == int(c.value) - 1);
            if (c.op == 3) return s.now >= 0 && 100 * s.time >= (c.type == 3 ? c.number[0] : float(c.value)) * s.length;
            return s.now >= 0 && s.time >= (c.type == 3 ? c.number[0] : float(c.value));
        case K::Timer:
            if (c.op == 0) return s.active;
            if (c.op == 1) return !s.active;
            return s.active && s.time >= c.number[0];
        case K::Movement: return s.reached == int(c.value) || !(c.value < t.path.size() && t.path[c.value].known);
        default: return true;
    }
}

// ---- Along its path. Orig: 0x00450EA0 (step), 0x00450A60 (turn), 0x00450E20 (arrived) ----
void Logic::moveActor(original::Scene& scene, Show& f, std::size_t tool, const LogicInput& in, float dt) {
    const Film::Tool& t = f.film->tools[tool];
    Show::Tool& s = f.tools[tool];
    Show::Actor& a = f.actors[std::size_t(t.player)];
    const bool camera = a.who == Show::Actor::Camera;
    if (s.next >= 0 && !s.paused) {
        const Film::Milestone& m = t.path[std::size_t(s.next)];
        Vec3 way = m.position - a.position;
        const float far = camera ? length(way) : length(flat(way));
        if (!camera && s.weight < 0 && way.z < -1 && far <= std::max(m.reach, s.speed * dt)) {  // above it: falls
            s.falling = std::min(s.falling - s.weight * dt, kFilmFall);
            a.position.z += std::max(-s.falling * dt, way.z);
            a.moved = true;
            return;
        }
        s.falling = 0;
        if (far <= std::max(m.reach, s.speed * dt)) {
            s.reached = s.next;
            const std::size_t next = std::size_t(s.next) + 1;
            if (s.reached == s.goal || next >= t.path.size() || !t.path[next].known) {
                s.next = -1;
                s.turning = false;
            } else {
                s.speed = m.speed;
                s.next = int(next);
                s.leg = 0;
            }
            return;
        }
        s.leg += dt;
        s.wanted = normalize(camera ? way : flat(way));
        s.turning = true;
        // Whoever circles round the point goes straight to it; not in the original.
        if (s.leg > 3 * far / std::max(s.speed, 1.0f) + 2 || camera) a.direction = s.wanted;
        const float speed = dot(a.direction, s.wanted) < 0 ? s.speed / 2 : s.speed;
        a.position += (camera ? s.wanted : a.direction) * (speed * dt);
        a.moved = true;
        if (!camera) {  // on the floor, or in a straight line for who flies
            const float drop = way.z * std::min(speed * dt / std::max(far, 1.0f), 1.0f);
            const bool hangs = a.node >= 0 && scene.nodes[std::size_t(a.node)].parent >= 0;  // then its path is not in the world
            const MeshHit floor = in.world && !hangs ? in.world->castMesh((a.position + Vec3{0, 0, 60}) * 0.01f, {0, 0, -1}, 1.4f, 0) : MeshHit{};
            const MeshHit there = in.world && !hangs ? in.world->castMesh((m.position + Vec3{0, 0, 60}) * 0.01f, {0, 0, -1}, 1.4f, 0) : MeshHit{};
            const float up = 60 - floor.distance * 100;
            if (floor.hit && there.hit && up < kFilmStep) a.position.z += up;
            else a.position.z += drop;
        }
    }
    if (s.turning) {
        const float cosine = dot(a.direction, s.wanted);
        if (cosine > 0.999f) {
            s.turning = false;
        } else {
            Vec3 d = a.direction + s.wanted * (((1 - cosine / 2) * t.turnMore + t.turnBase) * dt);
            if (cosine < -0.999f) d += cross(Vec3{0, 0, 1}, a.direction) * 0.05f;  // which way round?
            if (length(d) > 1e-4f) a.direction = normalize(d);
            if (t.turnBase <= 0 && t.turnMore <= 0) a.direction = s.wanted;
        }
        a.turned = true;
    }
}

void Logic::updateFilms(original::Scene& scene, const LogicInput& in, float dt) {
    const bool skip = std::exchange(skip_, false);
    std::erase_if(rests_, [&](Rest& r) { return (r.time += dt) >= r.length; });
    for (std::size_t k = 0; k < shows_.size(); ++k) {
        const std::shared_ptr<Show> held = shows_[k];
        Show& f = *held;
        if (skip) { cutFilm(scene, f, &in); continue; }
        const Film& film = *f.film;
        f.time += dt;
        bool busy = false;
        for (std::size_t i = 0; i < f.tools.size(); ++i) {
            Show::Tool& s = f.tools[i];
            const Film::Tool& t = film.tools[i];
            s.worked = s.active || t.kind == Film::Kind::Movement || (t.kind == Film::Kind::Clip && s.clip < 0);
            if (t.kind == Film::Kind::Clip && s.active && s.clip >= 0) {
                const ClipRef& r = clips_[std::size_t(s.clip)];
                const Track* track = r.track >= 0 ? &tracks_[std::size_t(r.track)] : nullptr;
                if (track && track->clip != s.clip) { s.active = s.worked = false; continue; }  // another took its place
                s.ended = ended(s.clip) || (track && (track->wrapped || track->segment != s.segment));
                const Film::Player& p = film.players[std::size_t(t.player)];
                if (s.ended && !(track && track->playing)) {
                    s.active = false;
                    if (p.idle >= 0 && p.idle != int(i) && f.tools[std::size_t(p.idle)].clip >= 0) {  // Orig: 0x0045B400
                        play(f.tools[std::size_t(p.idle)].clip, 0);
                        f.tools[std::size_t(p.idle)].active = true;
                        f.tools[std::size_t(p.idle)].segment = 0;
                    }
                }
                busy |= s.active && int(i) != p.idle && !(track && clips_[std::size_t(s.clip)].clip.segments[std::size_t(track->segment)].loop);
            } else if (t.kind == Film::Kind::Speech && s.active) {
                busy = true;
                if ((s.time += dt) >= s.length) {
                    s.active = false;
                    s.over = s.now;
                    s.index = s.index + 1 < int(t.voices.size()) ? s.index + 1 : 0;
                }
            } else if (t.kind == Film::Kind::Light && s.active) {
                const int n = nodeOf(scene, t.target);
                for (original::SceneLight& l : scene.lamps)
                    if (n >= 0 && l.node == n) {
                        l.strength += s.speed * dt;
                        if ((s.speed >= 0) == (l.strength >= s.wanted.x)) l.strength = s.wanted.x, s.active = false;
                    }
            } else if (t.kind == Film::Kind::Timer && s.active) {
                s.time += dt;
            } else if (t.kind == Film::Kind::Movement && (s.next >= 0 || s.turning)) {
                busy |= !s.paused || s.turning;
                moveActor(scene, f, i, in, dt);
            }
        }
        if (f.zoomTool >= 0) {
            f.zoomTime += dt;
            filmFov_ = lerp(f.zoomFrom, f.zoomTo, f.zoomLength > 0 ? std::min(f.zoomTime / f.zoomLength, 1.0f) : 1.0f);
        }
        if (f.event >= int(film.events.size())) { endFilm(scene, f, &in); continue; }

        const Film::Event& e = film.events[std::size_t(f.event)];
        for (std::size_t n = 0; n < film.events.size(); ++n)
            for (std::size_t c = 0; c < film.events[n].conditions.size(); ++c) {
                const Film::Signal& q = film.events[n].conditions[c];
                if (q.tool < 0 || f.tools[std::size_t(q.tool)].worked) f.held[n][c] = filmHolds(f, q);
            }
        const std::vector<bool>& holds = f.held[std::size_t(f.event)];
        bool all = true, clock = false, walk = false;
        for (std::size_t c = 0; c < e.conditions.size(); ++c) {
            all &= holds[c];
            const int tool = e.conditions[c].tool;
            walk |= !holds[c] && tool >= 0 && film.tools[std::size_t(tool)].kind == Film::Kind::Movement;
            clock |= !holds[c] && tool >= 0 && film.tools[std::size_t(tool)].kind == Film::Kind::Timer && f.tools[std::size_t(tool)].active;
        }
        f.waited += dt;
        f.quiet = busy || clock ? 0 : f.quiet + dt;
        if (!all && e.enabled && (!walk || f.waited < kLongest) && f.quiet < kQuiet) continue;
        if (!all && e.enabled && filmTrouble.size() < 100) {
            std::string w = film.name + ", event " + std::to_string(f.event) + " waits for";
            for (std::size_t c = 0; c < e.conditions.size(); ++c)
                if (!holds[c]) {
                    const int tool = e.conditions[c].tool;
                    w += " " + (tool < 0 ? std::string("film") : film.players[std::size_t(film.tools[std::size_t(tool)].player)].name + "/" + film.tools[std::size_t(tool)].name) + " " +
                         std::to_string(e.conditions[c].op) + ":" + std::to_string(e.conditions[c].type == 3 ? int(e.conditions[c].number[0]) : int(e.conditions[c].value));
                }
            filmTrouble.push_back(std::move(w));
        }
        if (e.enabled)  // one that is switched off is passed over. Orig: 0x0045BE40
            for (const Film::Signal& a : e.actions) filmAct(scene, f, a, &in);
        if (e.last) { endFilm(scene, f, &in); continue; }
        int next = f.event + 1;
        if (next == film.cut) ++next;
        f.to(next);
        changed(f.object);
    }
    std::erase_if(shows_, [](const auto& f) { return f->over; });
}

void Logic::skipFilms() { skip_ = filming(); }
void Logic::stopFilm(original::Scene& scene, int object) {
    for (std::size_t i = 0; i < shows_.size(); ++i)
        if (shows_[i]->object == object && !shows_[i]->over) {
            const auto f = shows_[i];
            cutFilm(scene, *f, now_);
        }
    if (!state_[std::size_t(object)].busy) return;
    state_[std::size_t(object)].busy = false;  // one without a film of its own
    state_[std::size_t(object)].ended = true;
}
// The event "<CUT>" does all that is needed to leave the film at once; without it the last one does.
void Logic::cutFilm(original::Scene& scene, Show& f, const LogicInput* in) {
    if (f.over || f.film->events.empty()) return;
    f.cutting = true;
    const std::size_t e = f.film->cut >= 0 ? std::size_t(f.film->cut) : f.film->events.size() - 1;
    for (const Film::Signal& a : f.film->events[e].actions) filmAct(scene, f, a, in);
    for (const Show::Behind& b : f.behind)
        if (hush) hush(b.speech);
    endFilm(scene, f, in);
}
void Logic::abandon(Show& f) {
    for (const Show::Tool& s : f.tools)
        if (s.clip >= 0) clips_[std::size_t(s.clip)].segment = 0;
    for (Track& t : tracks_)
        if (t.hero) t.playing = t.posed = false;
    state_[std::size_t(f.object)].busy = false;
}
void Logic::endFilm(original::Scene& scene, Show& f, const LogicInput* in) {
    if (f.over) return;
    f.over = true;
    for (std::size_t i = 0; i < f.tools.size(); ++i) {
        const Show::Tool& s = f.tools[i];
        // Who is still speaking finishes, unless the film is broken off. Orig: 0x0045BFC0
        if (s.active && s.voiced) {
            if (!f.cutting) rests_.push_back({s.lines, s.time, s.length, s.speech, true});
            else if (hush) hush(s.speech);
        }
        if (f.film->tools[i].kind == Film::Kind::Body)  // back to what the figure does itself
            for (Gaze& g : gazes_)
                if (g.head.uid == f.film->tools[i].target.uid) g.looking = false;
        const std::vector<std::uint32_t>& faces = f.film->tools[i].faces;
        if (s.active && s.now >= 0 && s.now < int(faces.size()) && (f.cutting || !s.voiced))
            if (FacePlayer* who = face(faces[std::size_t(s.now)])) who->hush();
    }
    for (Show::Actor& a : f.actors) {
        if (!a.moved && !a.turned) continue;
        Vec3 at = a.position, way = a.direction;
        if (const int up = a.node >= 0 ? scene.nodes[std::size_t(a.node)].parent : -1; up >= 0) {
            const Mat4& m = scene.nodes[std::size_t(up)].world;
            at = transformPoint(at, m);
            way = normalize(transformPoint(a.position + a.direction, m) - at);
        }
        if (a.who == Show::Actor::Hero) {
            // Not where nothing is below him, which is only for the picture.
            const bool floor = in && in->world && in->world->castMesh((a.position + Vec3{0, 0, 50}) * 0.01f, {0, 0, -1}, 10, 0).hit;
            if (a.moved) events.teleport = (floor || !f.heroStart ? a.position : *f.heroStart) + Vec3{0, 0, 20};
            if (a.turned) events.look = a.direction;
        } else if (a.who == Show::Actor::Person) {
            characters[std::size_t(a.index)].filmed(at, way);
        } else if (a.who == Show::Actor::Boss) {
            bosses[std::size_t(a.index)]->filmed(a.moved ? &at : nullptr, a.turned ? &way : nullptr);
        }
    }
    poseFilms(scene);
    abandon(f);
    if (std::none_of(shows_.begin(), shows_.end(), [](const auto& s) { return !s->over; })) filmCamera_ = -1;
    State& s = state_[std::size_t(f.object)];
    s.ended = true;
    toCheckPoint(scene);
    changed(f.object);
}
void Logic::toCheckPoint(const original::Scene& scene) {
    if (afterFilm_ < 0) return;
    events.teleport = place(scene.nodes[std::size_t(afterFilm_)].world);
    afterFilm_ = -1;
}

// ---- What there is to see ----
void Logic::poseFilms(original::Scene& scene) const {
    for (const auto& f : shows_)
        for (std::size_t i = 0; i < f->actors.size(); ++i) {
            const Show::Actor& a = f->actors[i];
            if (a.node < 0) continue;
            if (a.who == Show::Actor::Camera) {
                const Film::Tool* path = nullptr;
                for (const int t : f->film->players[i].tools)
                    if (f->film->tools[std::size_t(t)].kind == Film::Kind::Movement) path = &f->film->tools[std::size_t(t)];
                if (!path) continue;
                Vec3 look = a.direction;
                if (path->follow == 2 && length(path->offset) > 1e-3f) look = path->offset;
                if (path->follow == 3) {
                    std::optional<Vec3> at;
                    if (const int n = nodeOf(scene, path->watched); n >= 0) at = place(scene.nodes[std::size_t(n)].world);
                    else if (isHero(path->watched))
                        for (const Show::Actor& h : f->actors)
                            if (h.who == Show::Actor::Hero) at = h.position + Vec3{0, 0, 80};
                    // He need not have a part in it: then it looks at where he stands.
                    if (!at && isHero(path->watched) && heroAt_) at = *heroAt_ + Vec3{0, 0, 80};
                    if (!at) continue;
                    look = *at - a.position;
                } else if (!a.moved && !a.turned) {
                    continue;
                }
                if (length(look) < 1e-3f) continue;
                const Vec3 z = -normalize(look), x = normalize(cross({0, 0, 1}, z)), y = cross(z, x);
                Mat4 m = Mat4::identity();
                for (int k = 0; k < 3; ++k) { m.m[0][k] = x[k]; m.m[1][k] = y[k]; m.m[2][k] = z[k]; m.m[3][k] = a.position[k]; }
                put(scene, a.node, m);
                continue;
            }
            if (!a.moved && !a.turned) continue;
            Mat4 m = a.rest;
            if (a.turned || a.who != Show::Actor::Node) m = Mat4::rotationZ(std::atan2(-a.direction.x, a.direction.y) + kPi);
            // For a thing the place is one in the scene: what it hangs from must not count twice.
            Vec3 at = a.position;
            if (const original::SceneNode& n = scene.nodes[std::size_t(a.node)]; a.who == Show::Actor::Node && n.parent >= 0) {
                at = transformPoint(at, affineInverse(scene.nodes[std::size_t(n.parent)].world));
                if (n.hasUser) at = transformPoint(at, affineInverse(n.local));
            }
            for (int k = 0; k < 3; ++k) m.m[3][k] = at[k];
            put(scene, a.node, m);
        }
}
bool Logic::poseHero(original::Scene& hero, float alpha) const {
    if (shows_.empty()) return false;
    bool any = false;
    original::Pose p;
    // While a film walks him along a path, his standing and talking clips ("ACY...") must not
    // hide his own walk, or he glides over the ground.
    bool walking = false;
    int standing = -1;  // in clips_
    for (const auto& f : shows_)
        for (std::size_t i = 0; i < f->film->players.size(); ++i) {
            const Film::Player& who = f->film->players[i];
            if (f->actors[i].who != Show::Actor::Hero) continue;
            if (who.idle >= 0) standing = f->tools[std::size_t(who.idle)].clip;
            for (const int k : who.tools) {
                const Show::Tool& s = f->tools[std::size_t(k)];
                walking |= f->film->tools[std::size_t(k)].kind == Film::Kind::Movement && s.next >= 0 && !s.paused;
            }
        }
    for (const Track& t : tracks_) {
        if (!t.hero || !t.posed || t.clip < 0) continue;
        if (walking && (t.clip == standing || clips_[std::size_t(t.clip)].clip.name.find("ACY") != std::string::npos)) continue;
        t.set.sample(clips_[std::size_t(t.clip)].clip.animation, lerp(t.previous, t.frame, alpha), p);
        t.binding.apply(p, hero);
        any = true;
    }
    return any;
}
std::optional<Logic::FilmedHero> Logic::filmedHero() const {
    if (shows_.empty()) return std::nullopt;
    FilmedHero h;
    for (const auto& f : shows_)
        for (const Show::Actor& a : f->actors)
            if (a.who == Show::Actor::Hero) h = {a.moved, a.turned, a.hidden, a.position, a.direction};
    return h;
}
int Logic::camera() const {
    return filmCamera_ >= 0 ? filmCamera_ : camera_ < 0 ? sceneCamera_ : state_[std::size_t(camera_)].node;
}
float Logic::cameraFov() const { return filmCamera_ >= 0 ? filmFov_ : camera_ < 0 ? sceneFov_ : 0; }
void Logic::useSceneCamera(const original::Scene& scene) {
    for (const Film& f : data_.films)
        for (const auto& t : f.tools)
            if (t.kind == Film::Kind::Camera) return;
    for (std::size_t i = 0; i < scene.nodes.size(); ++i)
        if (const auto& n = scene.nodes[i]; n.fov > 0 && n.name != "<Libre>") {  // that is the editor's
            sceneCamera_ = int(i);
            sceneFov_ = n.fov;
            return;
        }
}
const std::string* Logic::subtitle(bool* voiced) const {
    const std::vector<Line>* lines = nullptr;  // of who spoke up last
    int speech = 0;
    float t = 0;
    const auto take = [&](const auto& s) {
        if (s.lines.empty() || (lines && s.speech < speech)) return;
        lines = &s.lines;
        speech = s.speech;
        t = s.time;
        if (voiced) *voiced = s.voiced;
    };
    for (const auto& f : shows_)
        for (const Show::Tool& s : f->tools)
            if (s.active) take(s);
    for (const Rest& r : rests_) take(r);
    if (!lines) return nullptr;
    for (const Line& l : *lines) {
        if (t < l.seconds) return &l.text;
        t -= l.seconds;
    }
    return &lines->back().text;
}
}  // namespace et
