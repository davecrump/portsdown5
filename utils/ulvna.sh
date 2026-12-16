#! /bin/bash

# Compile vna

# set -x

sudo killall portsdown5 >/dev/null 2>/dev/null
sudo killall limeview >/dev/null 2>/dev/null
sudo killall sa_if >/dev/null 2>/dev/null
sudo killall sa_bv >/dev/null 2>/dev/null
sudo killall nf_meter >/dev/null 2>/dev/null
sudo killall vna >/dev/null 2>/dev/null

echo Compiling vna.c

cd /home/pi/portsdown/src/vna

touch vna.c

make -j 4 -O 
if [ $? != "0" ]; then
  echo
  echo "failed install"
  cd /home/pi
  exit
fi

cd /home/pi

mv /home/pi/portsdown/src/vna/vna /home/pi/portsdown/bin/vna

/home/pi/portsdown/bin/vna


