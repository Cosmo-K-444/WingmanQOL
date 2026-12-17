# USB gadget design

Goal: companion link over USB without disturbing stock USB audio
and MIDI.

## Rules

1. Stock audio and MIDI functions stay exactly as shipped.
2. We only add a network function to the composite gadget.
3. The on-unit service has no auth; the USB network link is the
   boundary. Anyone with USB access to the unit can use the API.
4. The gadget script is dry-run by default.
   - Applying is a deliberate, on-unit step after capture.
   - Nothing in this repo runs it against a real gadget.

## Design

- Network function, in preference order:
  1. CDC NCM: Mac and Linux, fastest of the three.
  2. CDC ECM: fallback where NCM is unavailable.
  3. RNDIS: Windows hosts, needs OS descriptors to bind cleanly.
- Addressing:
  1. mDNS name: `wingman.local`.
  2. Fallback fixed address: `192.168.155.1/24`.
  3. Both are config values, not constants:
     `USB_NET_ADDRESS`, `USB_NET_PREFIX`, `MDNS_NAME`
     in `WingmanQOL/supervisor.conf`.
- Service port: HTTPS 7443 by default, `service.https_port` in
  settings. 0.3.35 removed HTTP 7411 completely; no HTTP fallback.
- Trusted computer only:
  - Developer Mode also exposes other USB services.
  - Our service has no auth, so physical USB access is the gate.

## Capture first, on the unit

Before any apply step, record the stock layout:

1. List `/sys/kernel/config/usb_gadget/` and each gadget's
   `functions/` and `configs/` entries.
2. Note which functions provide audio and MIDI, and their names.
3. Note the current network function, if the stock build has one.
4. Check the host side:
   - Mac or Linux: does a network interface appear?
   - Windows: does an RNDIS adapter appear, or an unknown device?
5. Report the listing back before changing anything.

## F34 probe: 16 USB audio outputs on 1.4.0.8

Open question: whether 16-channel USB audio out is reachable on
firmware 1.4.0.8. Probe early, read-only:

1. Capture the audio function descriptors from the gadget tree:
   channel counts, sample rates, format entries.
2. On the host, list the audio device channel count in the DAW.
3. Record whether more than 2 output channels are advertised.
4. Do not reconfigure the audio function during the probe.
5. Result decides the Phase 8 scope:
   - 16 out advertised or configurable: full scope.
   - Stereo only, fixed: scoped channel counts, owner's call.

## Risks

- Composite re-enumeration can drop audio/MIDI mid-session.
  - Change gadget composition only at boot, never during playback.
- Windows RNDIS binding varies by host version.
  - Fallback: fixed address over ECM/NCM on Mac/Linux first.
- Address clashes if the host already uses 192.168.155.0/24.
  - The address is config; change it on the card, no rebuild.

## MAC stability (0.9.2)

- Unit `dev_addr` was random per boot while `host_addr`
  stayed fixed; Windows NCM wedge after reboot is the
  suspected result, replug clears it.
- Supervisor, reference-style: stop stock, refuse while app
  runs, bind-mount modified scheme patching only
  `dev_addr` to fixed `02:57:51:4d:50:43`
  (`usb.fixed_mac`, `usb.dev_addr` settings), restart
  gadget once early before stock, verify configfs
  identities, log before/after. Failure unmounts and
  restarts on the stock scheme; stock launch never blocks.
- Scheme auto-discovery in az0x/usb-gadget scheme dirs or
  `GADGET_SCHEME` in supervisor.conf; not found means
  inactive and logged, capture.txt lists candidates.
