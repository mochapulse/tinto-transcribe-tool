#!/bin/sh
set -eu
runner=$1
scratch=$2
mkdir -p "$scratch"
cp "$runner" "$scratch/runner"
printf '#!/bin/sh\nkill -ABRT $$\n' > "$scratch/tinto-cuda-probe"
chmod +x "$scratch/tinto-cuda-probe"
"$scratch/runner" 'CUDA backend unavailable'
printf '#!/bin/sh\nexec sleep 30\n' > "$scratch/tinto-cuda-probe"
"$scratch/runner" 'probe timed out'
