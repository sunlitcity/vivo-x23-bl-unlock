#!/system/bin/sh
# vivo X23 full-root helper (device side)
# usage: sh /data/local/tmp/su [-p] -c "cmd"   |   sh /data/local/tmp/su [-p]
PERM=0
if [ "$1" = "-p" ]; then PERM=1; shift; fi
WAIT=3
if [ -n "$SU_WAIT" ]; then WAIT=$SU_WAIT; fi
SETCON='sh -c "echo u:r:su:s0 > /proc/self/attr/current; exec /system/bin/sh"'
if [ "$1" = "-c" ]; then
  shift
  CMD="$*"
  if [ "$PERM" = "1" ]; then
    FULL="setenforce 0
$CMD
setenforce 1"
  else
    FULL="$CMD"
  fi
  b64=$(printf "%s" "$FULL" | base64 | tr -d "\n")
  ( printf "echo %s | base64 -d | %s\n" "$b64" "$SETCON"; sleep "$WAIT" ) | toybox nc -w 5 127.0.0.1 31337
else
  if [ "$PERM" = "1" ]; then
    ( printf "sh -c \"echo u:r:su:s0 > /proc/self/attr/current; setenforce 0; exec /system/bin/sh\"\n"; cat ) | toybox nc 127.0.0.1 31337
  else
    ( printf "sh -c \"echo u:r:su:s0 > /proc/self/attr/current; exec /system/bin/sh\"\n"; cat ) | toybox nc 127.0.0.1 31337
  fi
fi
