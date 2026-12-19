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

// Only a fully validated image may be staged. Configuration and boot selection
// are retried from the persistent pending record after a power interruption.
template <typename Store>
bool completeDeployment(Store& store) {
  if (!store.writeConfig() || !store.selectBoot() || !store.saveInstalled()) {
    store.restoreConfig();
    return false;
  }
  store.clearPending();
  return true;
}
