#!/bin/sh
#
# @author Ralf Habacker <ralf.habacker@freenet.de>
#

# the docker image to use
: "${ci_image:=opensuse/leap:15.6}"

# the distribution to use
: "${ci_distro:=}"

# enter source dir
# cd ~/src/kmymoney

case "$ci_distro" in
    (opensuse-leap|opensuse-leap-15.6)
        ci_image=opensuse/leap:15.6
        ;;
    (opensuse-tumbleweed)
        ci_image=opensuse/tumbleweed
        ;;
    (ubuntu)
        ci_image=ubuntu:20.10
        ;;
esac

#inside docker run
cat << EOF
#inside docker run the following commands

cd /mnt

tools/ci-install.sh
tools/ci-build.sh
EOF

env_file=/tmp/ci-env-$$
trap 'rm -f "$env_file"' EXIT HUP INT TERM

env | grep '^ci_' > "$env_file"

options=
shopts="export ci_parallel=$ci_parallel; export ci_distro=$ci_distro; export ci_variant=$ci_variant;"
if [ "$1" == "--use-host-display" ]; then
    options="-v $HOME/.Xauthority:/root/.Xauthority:rw --env=DISPLAY --net=host"
    shopts+=" export DISPLAY=$DISPLAY;"
fi

# workaround for chromium issues running as root
shopts+=" export LANG=C.UTF-8; export QTWEBENGINE_CHROMIUM_FLAGS='--remote-debugging-port= --disable-gpu'; export QTWEBENGINE_DISABLE_SANDBOX=1;"

# allow access to display
xhost +local:docker

# pull image
sudo docker pull $ci_image

# run container
sudo docker run \
    -v $PWD:/mnt \
    $options \
    --env-file="$env_file" \
    -it $ci_image \
    /bin/bash -c "cd /mnt; $shopts tools/ci-install.sh; tools/ci-build.sh; bash"

