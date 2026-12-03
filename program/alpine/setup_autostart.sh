set -e

apk add --no-cache build-base
make clean && make
install -m 755 dots_and_boxes /usr/local/bin/dots_and_boxes

cat > /usr/local/bin/dots_launcher <<'LAUNCH'
#!/bin/sh
clear
exec /usr/local/bin/dots_and_boxes
LAUNCH
chmod 755 /usr/local/bin/dots_launcher

cp -n /etc/inittab /etc/inittab.orig
sed -i 's#^tty1::.*#tty1::respawn:/sbin/getty -n -l /usr/local/bin/dots_launcher 38400 tty1#' /etc/inittab
grep '^tty1' /etc/inittab
echo "Done. Reboot to test.  (Alt+F2 gives a normal login on tty2 for maintenance.)"