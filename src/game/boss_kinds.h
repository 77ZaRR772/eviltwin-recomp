#pragma once
#include "game/boss.h"

// One maker per kind of boss; null if the object lacks what it needs.
namespace et {
std::unique_ptr<Boss> createJoce(const BossParts& p, int object);
std::unique_ptr<Boss> createVince(const BossParts& p, int object);
std::unique_ptr<Boss> createStephos(const BossParts& p, int object);
std::unique_ptr<Boss> createArchiboldo(const BossParts& p, int object);
std::unique_ptr<Boss> createDave(const BossParts& p, int object);
std::unique_ptr<Boss> createGiant(const BossParts& p, int object);
std::unique_ptr<Boss> createThrone(const BossParts& p, int object);
std::unique_ptr<Boss> createMaster(const BossParts& p, int object);
}  // namespace et
