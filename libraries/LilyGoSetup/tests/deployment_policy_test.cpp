#include "../src/DeploymentPolicy.h"
#include "../src/UpdaterBootPolicy.h"
#include <assert.h>

struct Transaction {
  int fail = 0;
  int config = 0;
  int boot = 0;
  int installed = 0;
  bool pending = true;
  bool writeConfig() { config = 1; return fail != 1; }
  bool selectBoot() { boot = 1; return fail != 2; }
  bool saveInstalled() { if (fail == 3) return false; installed = 1; return true; }
  void restoreConfig() { config = 0; }
  void clearPending() { pending = false; }
};

int main() {
  assert(!lilygoBootInstalledApp(false, false, LILYGO_BOOT_TICKET_MAGIC));
  assert(!lilygoBootInstalledApp(false, true, 0));
  assert(lilygoBootInstalledApp(false, true, LILYGO_BOOT_TICKET_MAGIC));
  assert(lilygoBootInstalledApp(true, false, 0));

  DeploymentIdentity old{7, 1000};
  assert(deploymentAction(old, {7, 1000}) == DeploymentAction::None);
  assert(deploymentAction(old, {8, 1000}) == DeploymentAction::Configure);
  assert(deploymentAction(old, {8, 2000}) == DeploymentAction::Install);
  assert(deploymentAction(old, {9, 500}) == DeploymentAction::Install);
  assert(deploymentAction({7, 0}, {8, 0}) == DeploymentAction::Install);
  assert(deploymentAction({}, {1, 0}) == DeploymentAction::Install);
  assert(deploymentAction(old, {}) == DeploymentAction::None);
  assert(nextOtaSlot(-1) == 0 && nextOtaSlot(0) == 1 && nextOtaSlot(1) == 0);

  for (int fail = 1; fail <= 3; ++fail) {
    Transaction tx;
    tx.fail = fail;
    assert(!completeDeployment(tx));
    assert(tx.config == 0 && tx.installed == 0 && tx.pending);
    tx.fail = 0;
    assert(completeDeployment(tx));
    assert(tx.config == 1 && tx.boot == 1 && tx.installed == 1 && !tx.pending);
  }
}

