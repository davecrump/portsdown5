#!/bin/bash

# KLP Install script by davecrump
# Run manually after normal Portsdown 5 install

################################## FUNCTIONS ####################################

# Define Function to Read from Config File ######################################
get_config_var() {
lua - "$1" "$2" <<EOF
local key=assert(arg[1])
local fn=assert(arg[2])
local file=assert(io.open(fn))
for line in file:lines() do
local val = line:match("^#?%s*"..key.."=(.*)$")
if (val ~= nil) then
print(val)
break
end
end
EOF
}


# Define function to write messages to build log ################################
BuildLogMsg() {
  if [[ "$1" != "0" ]]; then
    echo $(date -u) "Build Fail    " "$2" | sudo tee -a /home/pi/p5_klp_build_log.txt  > /dev/null
    BUILD_STATUS="Fail"
  fi
}


# Define function to write messages to screen during update #####################
DisplayUpdateMsg() {
  # Delete any old update message image
  rm /home/pi/tmp/update.jpg >/dev/null 2>/dev/null

  # Create the update image in the tempfs folder
  convert -font "FreeSans" -size 800x480 xc:white \
    -gravity North -pointsize 40 -annotate 0 "Updating Portsdown Software" \
    -gravity Center -pointsize 50 -annotate 0 "$1""\n\nPlease wait" \
    -gravity South -pointsize 50 -annotate 0 "DO NOT TURN POWER OFF" \
    /home/pi/tmp/update.jpg

  # Rotate for screen orientation
  convert /home/pi/tmp/update.jpg -rotate "$FBORIENTATION" /home/pi/tmp/update.jpg

  # Display the update message on the desktop - note only works for update!
  /home/pi/tmp/img2fb -f /home/pi/tmp/update.jpg

  # Display for web
  /home/pi/portsdown/scripts/single_screen_grab_for_web.sh &
}


################################## START HERE #####################################

BUILD_STATUS="Success"
SCONFIGFILE="/home/pi/portsdown/configs/system_config.txt"
FBORIENTATION="0"

# Create first entry for the build error log
echo $(date -u) "KLP Build started" | sudo tee -a /home/pi/p5_klp_build_log.txt  > /dev/null
sudo chown pi:pi /home/pi/p5_klp_build_log.txt

# Check current user
whoami | grep -q pi
if [ $? != 0 ]; then
  echo "Install must be performed as user pi"
  BuildLogMsg "1" "Exiting, not user pi"
  exit
fi


# Make sure that there aren't any applications running
source ~/portsdown/utils/stop.sh


# Compile the KLP applications
echo
echo "---------------------------"
echo "----- Compiling sa_bv -----"
echo "---------------------------"
cd ~/portsdown/src/sa_bv
touch sa_bv.c
make -j 4 -O 
  SUCCESS=$?; BuildLogMsg $SUCCESS "KLP sa_bv compile"
cd ~
mv ~/portsdown/src/sa_bv/sa_bv ~/portsdown/bin/sa_bv


echo
echo "---------------------------"
echo "----- Compiling sa_if -----"
echo "---------------------------"
cd ~/portsdown/src/sa_if_wb
touch sa_if.c
make -j 4 -O 
  SUCCESS=$?; BuildLogMsg $SUCCESS "KLP sa_if compile"
cd ~
mv ~/portsdown/src/sa_if_wb/sa_if ~/portsdown/bin/sa_if


echo
echo "----------------------------"
echo "----- Compiling sa_sdr -----"
echo "----------------------------"

cd ~/portsdown/src/sa_sdr
touch sa_sdr.c
make -j 4 -O 
  SUCCESS=$?; BuildLogMsg $SUCCESS "KLP sa_sdr compile"
cd ~
mv ~/portsdown/src/sa_sdr/sa_sdr ~/portsdown/bin/sa_sdr


echo
echo "------------------------------"
echo "----- Compiling sa_sched -----"
echo "------------------------------"

cd ~/portsdown/src/sa_sched
touch sa_sched.c
make -j 4 -O 
  SUCCESS=$?; BuildLogMsg $SUCCESS "KLP sa_sdr compile"
cd ~
mv ~/portsdown/src/sa_sched/sa_sched ~/portsdown/bin/sa_sched


echo
echo "------------------------"
echo "----- enabling i2c -----"
echo "------------------------"

sudo raspi-config nonint do_i2c 0
  SUCCESS=$?; BuildLogMsg $SUCCESS "i2c Enable"


# Report results
if [ "$BUILD_STATUS" == "Fail" ] ; then
  echo $(date -u) "KLP Build fail" | sudo tee -a /home/pi/p5_klp_build_log.txt  > /dev/null
  echo
  echo "!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!"
  echo "!!!!!      KLP Build complete with errors    !!!!!!!"
  echo "!!!!!       Read log below for details       !!!!!!!"
  echo "!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!"
  echo
  cat /home/pi/p5_klp_build_log.txt
  echo
else
  echo
  echo "--------------------------------------------"
  echo "----- Successful KLP Build, no errors  -----"
  echo "-----                                  -----"
  echo "--------------------------------------------"
fi

exit





