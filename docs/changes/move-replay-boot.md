## Tools
- **The Move's replay checks no longer report a false difference on a busy computer.** The test harness could start
  playing one block before the test's notes were queued when the plugin finished starting at the wrong moment, which
  shifted the whole recording; it now waits for the start without playing.
