# Board diagnostic storage

## Decision

Store up to 24 diagnostic events in the existing NVS partition. Write an event
to a spare ring position, then publish an alternating header. Each header
includes a checksum of the reconstructed queue. A reset during a write leaves
the previous header and its events available. Acknowledgements advance the
header only after the manager accepts the batch. Both headers are verified
before acknowledged event keys are removed, freeing space for other NVS users.

## Consequences

The queue survives deep sleep and power resets without changing the partition
layout. NVS wear leveling reduces flash wear. Each event and acknowledgement
still writes a header, and sustained failures increase flash traffic. Check
physical wear and free NVS space on long-running boards before increasing
instrumentation or queue size. If writes become a problem, consider buffering
in RTC memory and checkpointing to NVS, with an explicit power-loss trade-off.

The board drops the oldest event when full and reports a cumulative loss count.
The manager retains sequence watermarks to reject old retries after retention
or clearing. These small records remain after history is cleared.
