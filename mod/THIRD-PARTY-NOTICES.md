# Third-party notices

WingmanQOL itself is planned to be released under GPL-3.0. The
components below are used by the Companion File page and the
network browsing service. No third-party code is copied into this
repository unless stated here.

## Chonky2 (Companion file browser UI)

- Licence: MIT.
- Use: interface pattern / library for the Companion File page,
  as chosen for 0.3.59. The MIT licence text and copyright notice
  of the upstream project must ship with any bundled copy.
- MIT is compatible with GPL-3.0 distribution.

## Samba `smbclient` (SMB browsing)

- Licence: Samba is GPL-3.0-or-later overall; some Samba libraries
  (including libsmbclient) are LGPL-3.0-or-later.
- Use in WingmanQOL: the `smbclient` program is run as a separate
  subprocess. No Samba code or library is linked into WingmanQOL
  and none is copied into this repository.
- Packaging: if an `smbclient` binary is shipped on the card
  (expected location `WingmanQOL/bin/smbclient`, with its Samba
  library dependencies), it must be accompanied by the Samba
  licence texts and the corresponding source offer required by
  the GPL/LGPL. Until that packaging exists, SMB calls return
  "smbclient binary not packaged".

## Netatalk Client `afpcmd` (AFP browsing)

- Licence: GPL-2.0 (Netatalk Client, the afpfs-ng successor).
- Use in WingmanQOL: `afpcmd` is run as a separate helper
  subprocess only. GPL-2.0-only code must not be linked into a
  GPL-3.0 program, so no Netatalk code or library is linked,
  copied, or included in this repository; the service only execs
  the helper and reads its text output.
- Packaging: if an `afpcmd` binary is shipped on the card
  (expected location `WingmanQOL/bin/afpcmd`; current Netatalk
  Client also needs its `afpsld` daemon), it must be accompanied
  by the GPL-2.0 licence text and the corresponding source offer.
  Until that packaging exists, AFP calls return
  "afpcmd binary not packaged".
