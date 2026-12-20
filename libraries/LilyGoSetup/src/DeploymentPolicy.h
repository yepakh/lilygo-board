#pragma once
#include <stdint.h>

// Deployment IDs distinguish configuration changes and selection of older images.
// A nonzero upload timestamp identifies an image across configuration snapshots.
struct DeploymentIdentity {
  uint64_t id;
  uint64_t uploadedAt;
};

enum class DeploymentAction { None, Configure, Install };

inline DeploymentAction deploymentAction(DeploymentIdentity current, DeploymentIdentity next) {
  if (!next.id) return DeploymentAction::None;
  if (current.id == next.id && current.uploadedAt == next.uploadedAt) return DeploymentAction::None;
  if (current.id && next.uploadedAt && current.uploadedAt == next.uploadedAt)
    return DeploymentAction::Configure;
  return DeploymentAction::Install;
}

inline int nextOtaSlot(int installedSlot) { return installedSlot == 0 ? 1 : 0; }

// Prefer the selected slot only after validating the complete image.
template <typename Verifier>
int findVerifiedSlot(Verifier& verifier, int preferred) {
  if ((preferred == 0 || preferred == 1) && verifier.verify(preferred)) return preferred;
  for (int slot = 0; slot < 2; ++slot) {
    if (slot != preferred && verifier.verify(slot)) return slot;
  }
  return -1;
}

enum class DeploymentCompletion { Installed, RolledBack, RecoveryRequired };

// A failed rollback or journal removal must keep the updater in control.
template <typename Store>
DeploymentCompletion rollbackDeployment(Store& store) {
  bool configRestored = store.restoreConfig();
  bool bootRestored = store.restoreBoot();
  if (!configRestored || !bootRestored || !store.clearPending()) return DeploymentCompletion::RecoveryRequired;
  return DeploymentCompletion::RolledBack;
}

template <typename Store>
DeploymentCompletion completeDeployment(Store& store) {
  if (!store.writeConfig() || !store.selectBoot() || !store.saveInstalled()) {
    return rollbackDeployment(store);
  }
  return store.clearPending() ? DeploymentCompletion::Installed : DeploymentCompletion::RecoveryRequired;
}

// The installed record is the commit point. Reconcile its configuration if
// power was lost before the pending journal was removed.
template <typename Store>
bool finishCommittedDeployment(Store& store) {
  return store.writeConfig() && store.clearPending();
}
