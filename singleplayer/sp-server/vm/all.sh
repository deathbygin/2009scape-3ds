cd "$(dirname "$0")/.."; bash vm/cc.sh 2>&1 | grep error; bash vm/app.sh && bash vm/mksnap.sh && timeout 250 bash vm/snap.sh | grep -v "left out\|needs\|SNAP:  \|dice\|placed"

out-vm/spvm.exe pack out-vm/world.img vm/used.txt out-vm/world.pak
