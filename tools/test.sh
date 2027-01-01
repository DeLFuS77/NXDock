#!/bin/sh
# Builds and runs the tests that need no console, with the g++ of the devkitPro container.
# Run tools/build.sh once first: the catalog test uses the yyjson it fetches.
set -e
cd "$(dirname "$0")/.."
src="$(pwd -W 2>/dev/null || pwd)"
# --sanitize: the same tests built with AddressSanitizer and UndefinedBehaviorSanitizer, which stop
# at a read or a write out of place, memory used once freed, or undefined behaviour. The addresses
# are not randomized for them: the AddressSanitizer of GCC 12 can loop on a kernel that randomizes
# the most (WSL2), and setarch needs the seccomp filter of Docker out of the way.
san=""
wrap=""
opts=""
if [ "${1:-}" = "--sanitize" ]; then
  san="-g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined"
  wrap="setarch x86_64 -R"
  opts="--security-opt seccomp=unconfined -e ASAN_OPTIONS=detect_leaks=0 -e UBSAN_OPTIONS=print_stacktrace=1"
fi
MSYS_NO_PATHCONV=1 docker run --rm $opts -e SAN="$san" -v "$src:/src" -w /src devkitpro/devkita64 $wrap sh -c '
  set -e
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -o /tmp/json_test tests/json_test.cpp source/json.cpp && /tmp/json_test
  # installing without a server: split files and the USB protocol of Tinfoil
  g++ -std=c++23 -Wall -Wextra -O1 $SAN -Itests/shim -Isource -Iinclude -Icompat -o /tmp/local_test tests/local_test.cpp source/file_source.cpp source/fileops.cpp source/usb_tinfoil.cpp source/space_plan.cpp
  /tmp/local_test /tmp
  # the file list: delete, copy, move, split for FAT32, the folders never touched
  g++ -std=c++23 -Wall -Wextra -O1 $SAN -Itests/shim -Isource -Iinclude -Icompat -o /tmp/fileops_test tests/fileops_test.cpp source/fileops.cpp source/file_source.cpp
  /tmp/fileops_test /tmp
  # the signature of a new version of NXDock (minisign), with Monocypher as the build fetches it
  M=build/_deps/monocypher-src/src
  gcc -O1 $SAN -c -I$M -o /tmp/monocypher.o $M/monocypher.c
  gcc -O1 $SAN -c -I$M -I$M/optional -o /tmp/monocypher_ed.o $M/optional/monocypher-ed25519.c
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -I$M -I$M/optional -o /tmp/minisig_test tests/minisig_test.cpp source/minisig.cpp /tmp/monocypher.o /tmp/monocypher_ed.o
  /tmp/minisig_test
  # the order of versions and betas, for updating itself
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -o /tmp/version_test tests/version_test.cpp && /tmp/version_test
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -o /tmp/ascii_test tests/ascii_test.cpp && /tmp/ascii_test
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -o /tmp/stream_head_test tests/stream_head_test.cpp && /tmp/stream_head_test
  # the name and the icon of an unofficial build and of an official one, as the NACP has them
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -o /tmp/brand_test tests/brand_test.cpp && /tmp/brand_test CMakeLists.txt
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -DNXDOCK_OFFICIAL=1 -o /tmp/brand_official_test tests/brand_test.cpp && /tmp/brand_official_test CMakeLists.txt
  # In the console: the orders, the play time in words, without the game, the folders of mods
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -o /tmp/console_order_test tests/console_order_test.cpp source/console_order.cpp
  /tmp/console_order_test /tmp
  # the explorer next to the console, the updates of a folder, the marks the other way, the text viewer
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -o /tmp/file_match_test tests/file_match_test.cpp source/file_match.cpp source/console_order.cpp
  /tmp/file_match_test
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -o /tmp/text_view_test tests/text_view_test.cpp source/text_view.cpp
  /tmp/text_view_test /tmp
  # what NXDock writes for Atmosphère: the language of a game, the cheats that start on, Nintendo blocked
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -o /tmp/atmos_test tests/atmos_test.cpp source/atmos.cpp
  /tmp/atmos_test
  # USB 3.0 in system_settings.ini: added, replaced, uncommented, a section made, CRLF kept
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -o /tmp/usb30_test tests/usb30_test.cpp source/usb30_ini.cpp
  /tmp/usb30_test
  # the parental controls: its file and its PIN, what the library answers, the Album without homebrew
  gcc -O1 $SAN -c -Ibuild/_deps/yyjson-src/src -o /tmp/yyjson_child.o build/_deps/yyjson-src/src/yyjson.c
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -Ibuild/_deps/yyjson-src/src -o /tmp/child_test tests/child_test.cpp source/child.cpp source/hbl_ini.cpp /tmp/yyjson_child.o /usr/lib/x86_64-linux-gnu/libcrypto.so.3
  /tmp/child_test
  # how many cheats each game has, and the order of the list with it
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -Ibuild/_deps/yyjson-src/src -o /tmp/cheats_list_test tests/cheats_list_test.cpp source/cheats_list.cpp /tmp/yyjson_child.o
  /tmp/cheats_list_test
  # what titledb knows of updates and DLC, for the games not in the library
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -o /tmp/versions_test tests/versions_test.cpp source/versions_list.cpp -lpthread
  /tmp/versions_test
  # the vault of saves: zips written and read, and the list of the library app
  mkdir -p /tmp/zinc && cp /opt/devkitpro/portlibs/switch/include/zlib.h /opt/devkitpro/portlibs/switch/include/zconf.h /tmp/zinc/
  gcc -O1 $SAN -c -o /tmp/yyjson_v.o build/_deps/yyjson-src/src/yyjson.c
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -I/tmp/zinc -Ibuild/_deps/yyjson-src/src -o /tmp/vault_test tests/vault_test.cpp source/zip.cpp source/vault_json.cpp /tmp/yyjson_v.o /usr/lib/x86_64-linux-gnu/libz.so.1
  /tmp/vault_test /tmp
  # the check of every game cut by closing NXDock: written down, and gone on with
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -o /tmp/verify_round_test tests/verify_round_test.cpp source/verify_round.cpp
  /tmp/verify_round_test /tmp
  # shops of the kind of Tinfoil and Ownfoil: plain, zstd, zlib, encrypted
  cp /opt/devkitpro/portlibs/switch/include/zstd.h /opt/devkitpro/portlibs/switch/include/zstd_errors.h /tmp/zinc/
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -I/tmp/zinc -Ibuild/_deps/yyjson-src/src -o /tmp/shop_test tests/shop_test.cpp source/shop.cpp /tmp/yyjson_v.o /usr/lib/x86_64-linux-gnu/libz.so.1 /usr/lib/x86_64-linux-gnu/libzstd.so.1
  /tmp/shop_test
  # the shops that answer on the network, and the address away from home kept with a shop
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -I/tmp/zinc -Ibuild/_deps/yyjson-src/src -o /tmp/shop_find_test tests/shop_find_test.cpp source/shop_find.cpp source/shop.cpp /tmp/yyjson_v.o /usr/lib/x86_64-linux-gnu/libz.so.1 /usr/lib/x86_64-linux-gnu/libzstd.so.1
  /tmp/shop_find_test /tmp
  # the names of mod packages on the SD card, Korean ones made safe (#15)
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -o /tmp/mod_name_test tests/mod_name_test.cpp && /tmp/mod_name_test
  # how the dumps are named
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -o /tmp/dump_name_test tests/dump_name_test.cpp source/dump_name.cpp && /tmp/dump_name_test
  # waking the computer of the library: its MAC address, and the magic packet (E7)
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -o /tmp/wake_test tests/wake_test.cpp source/wake.cpp && /tmp/wake_test
  # mod packages put and taken away
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -I/tmp/zinc -o /tmp/mods_test tests/mods_test.cpp source/mods.cpp source/zip.cpp /usr/lib/x86_64-linux-gnu/libz.so.1
  /tmp/mods_test
  # the report for the library: only the logs, the history and the newest crash reports, deflated,
  # without the names of games and files nor addresses (#4)
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -I/tmp/zinc -o /tmp/report_test tests/report_test.cpp source/report.cpp source/zip.cpp /usr/lib/x86_64-linux-gnu/libz.so.1
  /tmp/report_test /tmp
  # the MTP responder of NXDock, with a fake cable
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -o /tmp/mtp_test tests/mtp_test.cpp source/mtp_proto.cpp source/mtp_storage.cpp
  /tmp/mtp_test /tmp
  # the saves over MTP, those of NXDock itself: replaced from a file explorer, deleted, cut half way
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Itests/shim_mtp -Isource -Icompat -o /tmp/mtp_saves_test tests/mtp_saves_test.cpp source/mtp_more.cpp source/dump_name.cpp source/mtp_proto.cpp source/mtp_storage.cpp source/i18n.cpp source/i18n_more.cpp source/i18n_tools.cpp
  /tmp/mtp_saves_test /tmp
  # the most memory a task took, for memory.log
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -o /tmp/lookup_test tests/lookup_test.cpp source/lookup.cpp -lpthread
  /tmp/lookup_test
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -o /tmp/memwatch_test tests/memwatch_test.cpp source/memwatch.cpp -lpthread
  /tmp/memwatch_test
  # the pipe of a file arriving over MTP: read slowly, with a limit, while the install is behind
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -pthread -Isource -o /tmp/mtp_pipe_test tests/mtp_pipe_test.cpp && /tmp/mtp_pipe_test
  # the connections to the library over the USB cable, with a pretend one: bytes lost, a slow reader
  g++ -std=c++23 -Wall -Wextra -O1 $SAN -pthread -Itests/shim -Isource -Icompat -o /tmp/cable_test tests/cable_test.cpp source/cable.cpp
  /tmp/cable_test
  # the check of the SD card, against fake cards made up here
  g++ -std=c++20 -Wall -Wextra -O2 -Isource -o /tmp/sdcheck_test tests/sdcheck_test.cpp source/sdcheck.cpp
  /tmp/sdcheck_test
  # the journal of an install cut by the console going off, cut at every byte and every step
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -o /tmp/resume_test tests/resume_test.cpp source/resume.cpp
  /tmp/resume_test /tmp
  # the rings of buffers of an install and the end of a short NCZ stream (#4)
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Iinclude -o /tmp/install_buffers_test tests/install_buffers_test.cpp && /tmp/install_buffers_test
  # the memory pool of nanovg-deko3d as the build leaves it: what is freed is used again
  N=build/_deps/nanovg-src
  g++ -std=c++20 -O1 $SAN -Itests/shim_dk -I$N/include -I$N/include/nanovg/framework -o /tmp/mem_pool_test tests/mem_pool_test.cpp $N/source/framework/CMemPool.cpp $N/source/framework/CIntrusiveTree.cpp
  /tmp/mem_pool_test
  # what a work leaves free on a storage: 2 % of its size, between 64 MB and 1 GB
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -o /tmp/space_margin_test tests/space_margin_test.cpp && /tmp/space_margin_test
  # clear errors and the check before installing, in every language
  g++ -std=c++23 -Wall -Wextra -O1 $SAN -Itests/shim -Isource -Iinclude -Icompat -o /tmp/errors_test tests/errors_test.cpp source/errors.cpp source/i18n_more.cpp source/precheck.cpp
  /tmp/errors_test
  gcc -O1 $SAN -c -o /tmp/yyjson.o build/_deps/yyjson-src/src/yyjson.c
  # the catalog, what the web sends (to install or to remove) and its answer, and the inventory with the console and the play time
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Ibuild/_deps/yyjson-src/src -o /tmp/catalog_test tests/catalog_test.cpp source/catalog.cpp source/json.cpp /tmp/yyjson.o && /tmp/catalog_test
  # what the library is told when the network goes and comes back
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -Ibuild/_deps/yyjson-src/src -o /tmp/push_test tests/push_test.cpp source/push.cpp source/catalog.cpp source/json.cpp /tmp/yyjson.o -lpthread
  /tmp/push_test
  # the styles of Settings › Look: colours that read well, the change between two, every language
  gcc -O1 $SAN -c -Ibuild/_deps/nanovg-src/include -Ibuild/_deps/nanovg-src/include/nanovg -Ibuild/_deps/stb_nanovg-src -o /tmp/nanovg.o build/_deps/nanovg-src/source/nanovg.c
  g++ -std=c++23 -Wall -Wextra -O1 $SAN -Itests/shim -Isource -Iinclude -Icompat -Ibuild/_deps/nanovg-src/include -o /tmp/style_test tests/style_test.cpp source/i18n_more.cpp /tmp/nanovg.o -lm
  /tmp/style_test
  # the rows a dialog shows so its buttons stay on the screen, and "1 update, 2 DLC"
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -o /tmp/dialog_fit_test tests/dialog_fit_test.cpp && /tmp/dialog_fit_test
  # every glyph tells what its button does: A on the button in focus, the rows of + run by theirs
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -o /tmp/button_glyphs_test tests/button_glyphs_test.cpp && /tmp/button_glyphs_test
  # the mark on a cover while its game installs or waits in the queue, and its place
  g++ -std=c++23 -Wall -Wextra -O1 $SAN -Isource -o /tmp/queue_mark_test tests/queue_mark_test.cpp
  /tmp/queue_mark_test
  # the texts of every language: none empty, the same % fields as the English one
  g++ -std=c++23 -Wall -Wextra -O1 $SAN -Itests/shim -Isource -o /tmp/texts_test tests/texts_test.cpp source/i18n.cpp source/i18n_more.cpp source/i18n_tools.cpp
  /tmp/texts_test
  # the sounds, with the synth the console runs
  g++ -std=c++20 -Wall -Wextra -O2 -Isource -o /tmp/sound_test tests/sound_test.cpp source/synth.cpp && /tmp/sound_test
  # game card images, which container a file is, and the install history
  g++ -std=c++23 -Wall -Wextra -O1 $SAN -Itests/shim -Isource -Iinclude -Icompat -Wno-missing-field-initializers -o /tmp/xci_history_test tests/xci_history_test.cpp source/yati/container/xci.cpp source/history.cpp && /tmp/xci_history_test /tmp
  # the LZ4 compressors of Nintendo against the blocks the library app makes, and NCZSECT2/3
  # against the NCA it gives of them; zstd and curl headers from the portlibs, the libraries of
  # the container
  mkdir -p /tmp/inc && cp -r /opt/devkitpro/portlibs/switch/include/curl /opt/devkitpro/portlibs/switch/include/zstd.h /opt/devkitpro/portlibs/switch/include/zstd_errors.h /tmp/inc/
  gcc -std=c11 -Wall -Wextra -O2 -Iinclude -c -o /tmp/lz4nintendo.o source/lz4nintendo.c
  g++ -std=c++20 -Wall -Wextra -O2 -Iinclude -o /tmp/lz4nintendo_test tests/lz4nintendo_test.cpp /tmp/lz4nintendo.o
  /tmp/lz4nintendo_test tests/fixtures/lz4nintendo_golden.txt LICENSE tests/fixtures/sample.jpg
  # the compressed storage of an NCA, written as Nintendo writes it (24A)
  g++ -std=c++20 -Wall -Wextra -O2 -Isource -Iinclude -o /tmp/romfs_lz4_test tests/romfs_lz4_test.cpp source/romfs_lz4.cpp /tmp/lz4nintendo.o /usr/lib/x86_64-linux-gnu/libcrypto.so.3 -lpthread
  /tmp/romfs_lz4_test
  # the RomFS of a game with its update, read as the console reads it (25B)
  g++ -std=c++20 -Wall -Wextra -O2 -Isource -Iinclude -o /tmp/patch_view_test tests/patch_view_test.cpp source/patch_view.cpp source/romfs_lz4.cpp source/merge_game.cpp source/merge_pack.cpp source/merge_nca.cpp /tmp/lz4nintendo.o /usr/lib/x86_64-linux-gnu/libcrypto.so.3 -lpthread
  /tmp/patch_view_test
  # the data level of a merged game, what is held again stored once, and its NCA (25C)
  g++ -std=c++20 -Wall -Wextra -O2 -Isource -Iinclude -o /tmp/merge_pack_test tests/merge_pack_test.cpp source/merge_pack.cpp source/merge_nca.cpp source/romfs_lz4.cpp /tmp/lz4nintendo.o /usr/lib/x86_64-linux-gnu/libcrypto.so.3 -lpthread
  /tmp/merge_pack_test
  # the CNMT and the meta NCA of a game merged with its update (25D)
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -o /tmp/merge_meta_test tests/merge_meta_test.cpp source/merge_meta.cpp /usr/lib/x86_64-linux-gnu/libcrypto.so.3
  /tmp/merge_meta_test
  # installing an optimized game takes away the updates merged into it
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Iinclude -o /tmp/merged_updates_test tests/merged_updates_test.cpp
  /tmp/merged_updates_test
  # an official update over a game NXDock compressed, or over an optimized one, stops it
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Iinclude -o /tmp/update_over_game_test tests/update_over_game_test.cpp
  /tmp/update_over_game_test
  # the recipe of a merged game, and its base made again for a newer update (25E)
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -Iinclude -o /tmp/merge_recipe_test tests/merge_recipe_test.cpp source/merge_recipe.cpp source/patch_view.cpp source/romfs_lz4.cpp /tmp/lz4nintendo.o
  /tmp/merge_recipe_test
  # the list of compressed games, the look for sigpatches (and the line of the page of a game) and the CNMT made again (24A)
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -o /tmp/compress_meta_test tests/compress_meta_test.cpp source/compress_meta.cpp
  /tmp/compress_meta_test
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -o /tmp/cnmt_patch_test tests/cnmt_patch_test.cpp source/cnmt_patch.cpp
  /tmp/cnmt_patch_test
  g++ -std=c++23 -Wall -Wextra -O2 -Itests/shim -Iinclude -Icompat -I/tmp/inc -o /tmp/nczsect_test tests/nczsect_test.cpp source/yati/nx/nczsect.cpp /tmp/lz4nintendo.o /usr/lib/x86_64-linux-gnu/libzstd.so.1
  /tmp/nczsect_test tests/fixtures
  # HTTPS with a pinned key: certificates made here, the pin checked against openssl
  mkdir -p /tmp/tls && cd /tmp/tls
  openssl req -x509 -newkey rsa:2048 -nodes -keyout rsa.key -out rsa.pem -days 2 -subj /CN=library 2>/dev/null
  openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes -keyout ec.key -out ec.pem -days 2 -subj /CN=other 2>/dev/null
  cd /src
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -Icompat -I/tmp/inc -DNXDOCK_VERSION=\"test\" -o /tmp/tls_pin_test tests/tls_pin_test.cpp source/tls_pin.cpp source/http.cpp source/cable_http.cpp source/cable.cpp /usr/lib/x86_64-linux-gnu/libcurl.so.4 -lpthread
  pin_of() { openssl x509 -in "$1" -pubkey -noout | openssl pkey -pubin -outform der | openssl dgst -sha256 -binary | base64; }
  /tmp/tls_pin_test /tmp/tls/ec.pem "sha256//$(pin_of /tmp/tls/ec.pem)"
  python3 tests/https_server.py 18766 /tmp/tls/rsa.pem /tmp/tls/rsa.key &
  tls_server=$!
  sleep 1
  /tmp/tls_pin_test /tmp/tls/rsa.pem "sha256//$(pin_of /tmp/tls/rsa.pem)" https://127.0.0.1:18766 /tmp/tls/ec.pem
  kill $tls_server
  # what the web asks of the queue
  g++ -std=c++20 -Wall -Wextra -O1 $SAN -Isource -Icompat -I/tmp/inc -Ibuild/_deps/yyjson-src/src -DNXDOCK_VERSION=\"test\" -o /tmp/queue_report_test tests/queue_report_test.cpp source/queue_report.cpp source/http.cpp source/cable_http.cpp source/cable.cpp source/tls_pin.cpp /tmp/yyjson.o /usr/lib/x86_64-linux-gnu/libcurl.so.4 -lpthread
  /tmp/queue_report_test
  # the network source, against a Range server that cuts answers on purpose
  g++ -std=c++23 -Wall -Wextra -O1 $SAN -Itests/shim -Isource -Iinclude -Icompat -I/tmp/inc -DNXDOCK_VERSION=\"test\" -o /tmp/http_source_test tests/http_source_test.cpp source/http_source.cpp source/http.cpp source/cable_http.cpp source/cable.cpp source/tls_pin.cpp /usr/lib/x86_64-linux-gnu/libcurl.so.4 -lpthread
  # and the same over the USB cable, with a library made up at the other end
  g++ -std=c++23 -Wall -Wextra -O1 $SAN -pthread -Itests/shim -Isource -Iinclude -Icompat -I/tmp/inc -DNXDOCK_VERSION=\"test\" -o /tmp/cable_http_test tests/cable_http_test.cpp source/cable_http.cpp source/cable.cpp source/http_source.cpp source/http.cpp source/tls_pin.cpp /usr/lib/x86_64-linux-gnu/libcurl.so.4
  /tmp/cable_http_test
  # and the whole of it: the port, the pairing, the cable pulled out, another computer, the network again
  g++ -std=c++23 -Wall -Wextra -O1 $SAN -pthread -Itests/shim -Isource -Iinclude -Icompat -I/tmp/inc -DNXDOCK_VERSION=\"test\" -o /tmp/cable_link_test tests/cable_link_test.cpp source/cable_service.cpp source/cable_http.cpp source/cable.cpp source/link.cpp source/config.cpp source/dump_name.cpp source/errors.cpp source/i18n.cpp source/i18n_more.cpp source/http.cpp source/json.cpp source/tls_pin.cpp /usr/lib/x86_64-linux-gnu/libcurl.so.4
  /tmp/cable_link_test /tmp
  size=12595257
  python3 tests/range_server.py 18765 $size testkey &
  server=$!
  for i in $(seq 1 50); do curl -s -o /dev/null http://127.0.0.1:18765/stats && break; sleep 0.2; done
  /tmp/http_source_test http://127.0.0.1:18765 $size; rc=$?
  kill $server
  exit $rc'
