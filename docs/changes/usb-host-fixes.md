## New
- **USB HOST on the SETUP page (FM-1).** The USB host can now be switched on and off from a card. Holding OCT− and
  OCT+ for a second still does the same. Every start is still with the USB host off.

## Fixed
- **USB host: the keys keep playing while a device connects (FM-1).** While a USB device was connecting, the FM-1's
  keys did not respond for up to a few seconds, and a note played over the TRS input in that moment could hang.
- **USB host: the octave stays (FM-1).** Holding OCT− and OCT+ to switch the USB port reset the octave to 0. It now
  stays as it was.
- **USB host: no pitch bend left on (FM-1).** Unplugging a keyboard, or giving the port back to the computer, while
  its pitch bend wheel was off centre left the FM-1 detuned. The bend now resets.
- **USB host: safer with faulty devices (FM-1).** A USB device sending packets larger than it announced can no
  longer disturb the FM-1.
