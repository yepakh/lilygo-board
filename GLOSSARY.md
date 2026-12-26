# Firmware Manager

The shared service and board firmware used to select and install LilyGo applications.

## Language

**Base firmware**:
The updater responsible for installing and starting application firmware.

**Base firmware release**:
An immutable, versioned **Base firmware** binary available through Firmware Manager.

**Base firmware selection**:
The **Base firmware release** designated for installation by boards using the manager.

**Application deployment**:
A selected application image and its matching configuration.

**Board**:
An independently identifiable LilyGo device.

**Boot session**:
An interval with a distinct elapsed-time origin.

**Diagnostic event**:
An observed occurrence recorded by a board during a boot session.

**Daily Dashboard**:
A board view combining prioritized bus departures, weather and a daily kind word.

**Daily forecast**:
The Daily Dashboard screen showing weather for the current Berlin day and the next nine days.

**Daily phrase**:
A short encouraging message selected for the local calendar day.

**Saved snapshot**:
The last successful data for a matching source, shown with its original update time.

**Manager time**:
UTC Unix seconds supplied by the Firmware Manager host clock to a board on the trusted LAN.
