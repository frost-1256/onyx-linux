#!/bin/sh
# Blank and unblank the greeter three times, showing whether the panel supplies stay on (run on the tablet, nobody logged in; needs dsiwatch)
p=$(pgrep -x phoc | head -1); u=$(stat -c %U /proc/$p)
[ "$u" = greetd ] || { echo "someone is logged in ($u), not touching the screen"; exit 1; }
q=$(pgrep -x phrog | head -1)
B=$(tr '\0' '\n' < /proc/$q/environ | sed -n 's/^DBUS_SESSION_BUS_ADDRESS=//p')
run() { case $1 in --off) v=3;; *) v=0;; esac; su -s /bin/sh greetd -c "DBUS_SESSION_BUS_ADDRESS='$B' gdbus call --session --dest org.gnome.Mutter.DisplayConfig --object-path /org/gnome/Mutter/DisplayConfig --method org.freedesktop.DBus.Properties.Set org.gnome.Mutter.DisplayConfig PowerSaveMode '<int32 $v>'" >/dev/null; }
R=/sys/kernel/debug/regulator/regulator_summary
st() { for r in vsim1 mt6370-dsv-vpos mt6370-dsv-vneg; do echo -n "$r users=$(awk -v r=$r '$1==r{print $3}' $R) hw=$(for d in /sys/class/regulator/*; do [ "$(cat $d/name)" = $r ] && cat $d/state; done)  "; done; echo; }
for i in 1 2 3; do
  run --off; for k in $(seq 30); do [ "$(cat /sys/class/drm/card*-DSI-1/dpms)" = Off ] && break; sleep 0.2; done; sleep 1
  echo "$i off: $(cat /sys/class/drm/card*-DSI-1/dpms)  $(st)"
  run --on; for k in $(seq 30); do [ "$(cat /sys/class/drm/card*-DSI-1/dpms)" = On ] && break; sleep 0.2; done; sleep 1
  echo "$i on:  $(cat /sys/class/drm/card*-DSI-1/dpms)  $(st)"
  dsiwatch 2 | tail -1
done
dmesg | grep -vF '[wlan]' | tail -8 | cut -c1-160
