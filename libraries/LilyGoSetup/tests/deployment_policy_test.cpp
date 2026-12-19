#include "../src/DeploymentPolicy.h"
#include "../src/UpdaterBootPolicy.h"
#include <assert.h>

struct Transaction {
  int fail = 0;
  bool restoreFails = false, bootRestoreFails = false, clearFails = false;
  int config = 0, boot = 0, installed = 0;
  bool pending = true;
  bool writeConfig() { config = 1; return fail != 1; }
  bool selectBoot() { boot = 1; return fail != 2; }
  bool saveInstalled() { if (fail == 3) return false; installed = 1; return true; }
  bool restoreConfig() { if (restoreFails) return false; config = 0; return true; }
  bool restoreBoot() { if (bootRestoreFails) return false; boot = 0; return true; }
  bool clearPending() { if (clearFails) return false; pending = false; return true; }
};

struct ImageVerifier {
  bool valid[2] = {false, true};
  bool verify(int slot) { return valid[slot]; }
};

int main() {
  assert(!lilygoBootInstalledApp(false, false, LILYGO_BOOT_TICKET_MAGIC));
  assert(!lilygoBootInstalledApp(false, true, 0));
  assert(lilygoBootInstalledApp(false, true, LILYGO_BOOT_TICKET_MAGIC));
  assert(lilygoBootInstalledApp(true, false, 0));
  // With an OTA app selected and a pending journal, updater-originated sleep
  // must return to the factory updater to reconcile the journal.
  assert(!lilygoBootInstalledApp(true, false, LILYGO_SETUP_SLEEP_MAGIC));
  // An independently built app's sleep still resumes that selected app.
  assert(lilygoBootInstalledApp(true, false, 0));
  assert(lilygoBootInstalledApp(true, false, LILYGO_BOOT_TICKET_MAGIC));

  DeploymentIdentity old{7, 1000};
  assert(deploymentAction(old, {7, 1000}) == DeploymentAction::None);
  assert(deploymentAction(old, {8, 1000}) == DeploymentAction::Configure);
  assert(deploymentAction(old, {8, 2000}) == DeploymentAction::Install);
  assert(deploymentAction(old, {9, 500}) == DeploymentAction::Install);
  assert(deploymentAction({7, 0}, {8, 0}) == DeploymentAction::Install);
  assert(deploymentAction({}, {1, 0}) == DeploymentAction::Install);
  assert(deploymentAction(old, {}) == DeploymentAction::None);
  assert(nextOtaSlot(-1) == 0 && nextOtaSlot(0) == 1 && nextOtaSlot(1) == 0);

  // Slot 0 has a descriptor but a truncated image. Preserve bootable slot 1.
  ImageVerifier images;
  assert(findVerifiedSlot(images, -1) == 1);
  assert(findVerifiedSlot(images, 0) == 1);
  images.valid[1] = false;
  assert(findVerifiedSlot(images, -1) == -1);

  for (int fail = 1; fail <= 3; ++fail) {
    Transaction tx;
    tx.fail = fail;
    assert(completeDeployment(tx) == DeploymentCompletion::RolledBack);
    assert(tx.config == 0 && tx.boot == 0 && tx.installed == 0 && !tx.pending);
    // A later deployment can now be staged after a restart.
    tx.fail = 0;
    tx.pending = true;
    assert(completeDeployment(tx) == DeploymentCompletion::Installed);
    assert(tx.config == 1 && tx.boot == 1 && tx.installed == 1 && !tx.pending);
  }
  Transaction restoreFailure;
  restoreFailure.fail = 2;
  restoreFailure.restoreFails = true;
  assert(completeDeployment(restoreFailure) == DeploymentCompletion::RecoveryRequired);
  assert(restoreFailure.pending && restoreFailure.config == 1);
  Transaction bootFailure;
  bootFailure.fail = 3;
  bootFailure.bootRestoreFails = true;
  assert(completeDeployment(bootFailure) == DeploymentCompletion::RecoveryRequired);
  assert(bootFailure.pending && bootFailure.config == 0 && bootFailure.boot == 1);
  Transaction clearFailure;
  clearFailure.fail = 1;
  clearFailure.clearFails = true;
  assert(completeDeployment(clearFailure) == DeploymentCompletion::RecoveryRequired);
  assert(clearFailure.pending && clearFailure.config == 0);
  // A committed record may survive a reset before journal removal.
  Transaction committed;
  committed.fail = 1;
  assert(!finishCommittedDeployment(committed) && committed.pending);
  committed.fail = 0;
  assert(finishCommittedDeployment(committed) && !committed.pending);
  // A failed pending transaction is retired, allowing a different selection.
  Transaction failed;
  failed.fail = 1;
  assert(completeDeployment(failed) == DeploymentCompletion::RolledBack);
  assert(!failed.pending);
  assert(deploymentAction(old, {10, 3000}) == DeploymentAction::Install);

}
