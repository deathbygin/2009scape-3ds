# Copies the game and the server's interpreter here and makes the few changes that join them. The game itself is not touched.
import glob, os, re, shutil
R = '../../'
for d in ('source', 'core', 'vm'): os.makedirs(d, exist_ok=True)
def put(path, text):
    if not os.path.exists(path) or open(path, encoding='utf-8', newline='').read() != text: open(path, 'w', encoding='utf-8', newline='').write(text)
def get(path): return open(path, encoding='utf-8', newline='').read().replace('\r\n', '\n')
used = {}
def change(name, text, old, new, count=1):
    n = text.count(old)
    assert n == count, (name, old, n)
    return text.replace(old, new)
for p in glob.glob(R + 'app/source/*'):
    if not os.path.isfile(p): continue
    n = os.path.basename(p); s = get(p)
    # what this copy writes stays apart from the real game's
    s = s.replace('sdmc:/3ds/rs3ds', 'sdmc:/3ds/sp-test/game').replace('sdmc:/3ds/sp-test/game/cache', 'sdmc:/3ds/rs3ds/cache').replace('sdmc:/3ds/sp-test/game/xteas.json', 'sdmc:/3ds/rs3ds/xteas.json')
    s = s.replace('mallinfo()', 'spHeap()').replace('net_connect_hook = connectOnThread', 'net_connect_hook = NULL')
    if n == 'main.c':
        s = change(n, s, 'u32 __ctru_heap_size = 56 * 1024 * 1024;', 'u32 __ctru_heap_size = 68 * 1024 * 1024; // 12 more, for the server\n#include "sphost.inc"')
        s = change(n, s, '\tclockBegin();\n\tlogBegin();', '\tclockBegin();\n\tspFolders();\n\tlogBegin();')
        s = change(n, s, 'if (updatePage(argc, argv)) {', 'if (false) {')
        s = change(n, s, '\tpricesLoad();\n', '')
        s = change(n, s, '\tif (opened == 0) loadingTo("Making room', '\tif (opened == 0) { loadingTo("Starting the server", NULL, 92); spStart(); }\n\tif (opened == 0) loadingTo("Making room')
        s = change(n, s, '#include "prices.inc"', '#include "prices.inc"\n#include "spscript.inc"')
        s = change(n, s, '\t\treadServerFile();\n\t\tquitting = !loginScreen("", &sceneReady);', '\t\tquitting = !spPlay(&sceneReady);')
        s = change(n, s, '\t\t\t\tif (!loginScreen(clean', '\t\t\t\tstrcpy(password, "password1");\n\t\t\t\tif (!loginScreen(clean')
        s = change(n, s, '\t\tif (bench.running) benchFrame(frameMs);', '\t\tif (bench.running) benchFrame(frameMs);\n\t\tspFrame(frameMs);')
        s = change(n, s, '\tif (bench.out) fclose(bench.out);\n\t// Homebrew', '\tspStop();\n\tif (bench.out) fclose(bench.out);\n\t// Homebrew')
        s = change(n, s, '\tlogEnd("by the player");\n\treturn 0;', '\tlogEnd("by the player");\n\t_exit(0); // the server\'s thread ends with the program')
    if n == 'login.inc': s = change(n, s, 'static bool filesUpdate(void) {\n', 'static bool filesUpdate(void) {\n\treturn true; // the server has the same files as the game\n')
    if n == 'online.inc':
        s = change(n, s, '\tif (socReady) return true;\n\tif (!socBegin()) return false;', '\tif (socReady) return true;')
        s = change(n, s, '\t\tsocExit();\n\t\tfree(socBuffer);\n', '')
    # sharing the spare core: characters and sound go before the server, maps after it
    if n == 'mapload.inc': s = change(n, s, 'MAP_THREAD_STACK, priority, SPARE_CORE', 'MAP_THREAD_STACK, priority + 1, SPARE_CORE')
    if n == 'audio.inc': s = change(n, s, 'audioLoadLow = spare ? priority + 1', 'audioLoadLow = spare ? priority + 2')
    put('source/' + n, s)
for p in glob.glob(R + 'core/*.[ch]') + glob.glob(R + 'core/*.inc'):
    n = os.path.basename(p); s = get(p)
    put('core/' + n, ('#include "shim.h"\n' if n == 'netclient.c' else '') + s)
for n in ('vm.c', 'vm.h', 'ops.h', 'natives.c'): put('vm/' + n, get('../sp-server/vm/c/' + n))
for n in ('link.c', 'shim.h'): put('vm/' + n, get('../sp-app/source/' + n))
for n in ('sphost.inc', 'spscript.inc'): put('source/' + n, get(n))
m = get(R + 'app/Makefile'); m = change('Makefile', m, 'source ../core', 'source core vm'); m = change('Makefile', m, 'include ../core', 'include core vm')
m = m.replace('rs3ds_client', 'sp_game'); put('Makefile', m)
r = get(R + 'app/cia/rs3ds.rsf'); r = change('rsf', r, '"2009scape 3DS"', '"Singleplayer test"'); r = change('rsf', r, 'CTR-N-RS3D', 'CTR-N-SPPB'); r = change('rsf', r, '0xF2009', '0xF2010'); r = change('rsf', r, 'SystemModeExt                 : 124MB', 'SystemModeExt                 : 178MB')
r = change('rsf', r, 'TitleInfo:\n', 'RomFs:\n  RootPath: ../sp-app/romfs\n\nTitleInfo:\n'); put('cia/app.rsf', r)
