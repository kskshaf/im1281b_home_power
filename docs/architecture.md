# Architecture

The runtime data flow is intentionally small:

```text
libserialport I/O
    -> Modbus RTU frame assembly and protocol validation
    -> measurement/communication state machine
    -> atomic live-data output
    -> bounded notification queue
    -> single notification worker
       -> atomic alarm snapshot
       -> temporary mail adapter
```

## Module responsibilities

- `protocol.c`: Builds fixed commands, assembles responses and validates address, function, byte count and CRC. It has no file, thread or real-serial dependency in its unit tests.
- `monitor.c`: Confirms voltage, power, temperature and communication transitions from consecutive samples. It only emits immutable transition events.
- `file_output.c`: Serializes measurements and atomically replaces live-data, alarm snapshot and optional web-status files.
- `notifier.c`: Owns one bounded queue and one joinable worker. Events contain the measurement captured at transition time.
- `im1281b_home_power.c`: Parses configuration, owns serial reconnect/backoff and coordinates shutdown.
- `send_mail.sh`: Temporary external adapter. Core modules do not contain mailbox credentials or `msmtp` configuration.

## File and shutdown ordering

The live data is atomically published to `/run/im1281b/data`. For an alarm transition, the worker first publishes the event snapshot to `/run/im1281b/alarm_data` and then invokes the adapter. For recovery, it publishes the recovery snapshot, waits for the adapter to finish, and finally atomically clears the snapshot.

SIGINT and SIGTERM only set the stop flag in the signal handler. The main thread stops accepting events, joins the worker, closes the serial port, publishes `NONE` and then closes logging.

Automated tests use pure functions or the fake serial backend. They never access a real serial device, clear module energy, or send mail.
