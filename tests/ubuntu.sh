#!/usr/bin/env bash
set -euo pipefail
cmake -S . -B /tmp/build -DSG_TESTS=ON -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/build -j 4
ctest --test-dir /tmp/build --output-on-failure
DESTDIR=/tmp/package cmake --install /tmp/build
mkdir -p /tmp/package/DEBIAN
cat > /tmp/package/DEBIAN/control <<'EOF'
Package: simple-glitch
Version: 1.1.0
Architecture: amd64
Maintainer: AllegroMoltoV
Depends: obs-studio (>= 33.0.3), libqt6widgets6, libqt6svg6, qt6-svg-plugins
Description: Simple Glitch filters and dock for OBS Studio
EOF
dpkg-deb --build --root-owner-group /tmp/package /out/simple-glitch-1.1.0-x86_64-linux-gnu.deb
dpkg -i /out/*.deb
ldconfig
if [[ -f tests/launch.py ]]; then
 mkdir -p /usr/local/lib/x86_64-linux-gnu/obs-modules/plugins
 cp /tmp/build/sg-test.so /usr/local/lib/x86_64-linux-gnu/obs-modules/plugins/
 export LIBGL_ALWAYS_SOFTWARE=1 QT_QPA_PLATFORM=xcb XDG_RUNTIME_DIR=/tmp/sg-xdg
 mkdir -m 700 "$XDG_RUNTIME_DIR"
 for mode in run restore baseline sync single offset all group group_restore off_restore; do
  xvfb-run -a -s "-screen 0 1440x900x24" dbus-run-session -- python3 tests/launch.py /tmp/obs /out "$mode"
 done
 python3 tests/measure.py /out/{baseline,sync,single,offset}.txt
fi
