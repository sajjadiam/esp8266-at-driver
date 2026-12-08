# ESP-07B2A — API gap correction and documentation

Baseline 190ee8f804e1cb6cce47267a6f78790e08299d27. CI run 47996242960: host GCC/Clang passed; matrix
failed solely at API audit: full build missing esp8266_server_start and
esp8266_server_stop definitions; no disabled exports or duplicate definitions.
Remove dangling declarations, remove runtime compiled server capability
while retaining reserved switch and types. Add atomic invalid-config
regression even in full build; no stub or audit exemption. This is a
scope correction, not TCP server implementation. README replaces stale
increment status with current scoped implementation and links executable
host integration fixture. Preserve old README in Git history. Update
historical API/verification intro and firmware compatibility row.
Add catalog coverage document. Dedicated new board examples and detailed
feature switch audit remain open; no MCU specified and no HIL.
CI pending; no release approval or tag.
