# Independent base firmware partitions

Base firmware must remain recoverable while updating. We use the factory and test app partitions as two base slots, with a separate two-sector journal for trial and confirmed selection. This preserves the two existing application OTA slots and their sequence interpretation, at the cost of reduced FFat capacity and a one-time USB migration.

## Considered options

Using additional OTA subtypes would change the application OTA partition count and reinterpret existing selection data. Overwriting the factory updater in place would leave no working updater after an interrupted write.
