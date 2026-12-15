#!/usr/bin/env bash
# miami-auto.sh: tutto in un comando per il Motorola Edge 30 Neo (miami).
#
#   ./tools/miami-auto.sh            controlla gli strumenti, compila il kernel su GitHub, crea l'immagine, avvia
#   ./tools/miami-auto.sh check      solo controllo degli strumenti
#   ./tools/miami-auto.sh assets     solo ricerca dei file iOS (IPSW o DeviceTree/logo)
#   ./tools/miami-auto.sh kernel     solo kernel (GitHub Actions)
#   ./tools/miami-auto.sh image      solo payload + immagine di boot (kernel gia' scaricato)
#   ./tools/miami-auto.sh boot       solo fastboot boot dell'ultima immagine
#
# Variabili utili: FORCE_KERNEL=1 (ricompila anche se esiste), KERNEL=/percorso/kernel (usa un kernel tuo),
# REPO_NAME=nome (repo GitHub da creare, default ios-miami), WORK=cartella (default ~/veux),
# CONSOLE=1 (log del kernel a schermo al posto dell'interfaccia), SHIM_SCREEN=0 (niente schermata rossa se il loader riesce), CMDLINE="..." (boot-args tuoi).
# Tutto viene scritto anche in logs/miami-auto.log: se qualcosa fallisce, mandami quel file.
set -Eeuo pipefail
cd "$(dirname "$0")/.."
WORK=${WORK:-$HOME/veux}
REPO_NAME=${REPO_NAME:-ios-miami}
SHIM_SCREEN=${SHIM_SCREEN:-1}
mkdir -p logs shim/out research/ipsw-x ci
exec > >(tee -a logs/miami-auto.log) 2>&1
echo "=== miami-auto $(date '+%F %T') ==="

STAGE=start
trap 'echo; echo "ERRORE nella fase \"$STAGE\" (riga $LINENO). Mandami logs/miami-auto.log (le ultime 60 righe bastano)."' ERR

# Boot-args del primo avvio: touch, batteria, backlight e Bluetooth del veux sono spenti perche' sul miami
# l'hardware e' diverso (vedi MIAMI.md). rd=ufsroot0 + ufsrw=1: root su userdata (il kernel cerca la LUN da solo).
# Il kernel aggiunge da solo i suoi default (GPU, Metal, root ecc.): qui solo cio' che e' specifico del miami.
# vib/battery/charge: sul Redmi usano i gpio 0-5, che sul miami sono il bus del touch e altro. Il resto e' hardware del Redmi.
CMDLINE=${CMDLINE:-"debug=0xc serial=3 cpus=8 keepsyms=1 -noprogress veuxtouchspi=1 veuxvib=0 veuxbattery=0 veuxcharge=0 veuxbt=0 veuxmodem=0 veuxwlan=0 veuxbl=0 veuxpanelsleep=0 veuxtapwake=0 veuxfbflip=0 veuxfb_hz=30 veuxgpugov=0"}
[ "${GPU:-1}" = 0 ] && CMDLINE="$CMDLINE veuxmetal=0"
# CONSOLE=1: mostra il log del kernel sullo schermo (serve per leggere le righe "VEUX TOUCH", ma copre l'interfaccia).
if [ "${CONSOLE:-0}" = 1 ]; then CMDLINE="$CMDLINE veuxfb_noconsole=0 veuxconsole=1"; fi

need_cmds="git gh python3 fastboot aarch64-linux-gnu-gcc aarch64-linux-gnu-objcopy cpio gzip"

stage_check() {
	STAGE=check
	local missing=()
	for c in $need_cmds; do command -v "$c" >/dev/null || missing+=("$c"); done
	awk 'BEGIN{print strtonum("0x1")}' 2>/dev/null | grep -qx 1 || missing+=(gawk)
	if ((${#missing[@]})); then
		echo "Mancano: ${missing[*]}"
		echo "Ubuntu/Debian: sudo apt install git gh python3 fastboot gcc-aarch64-linux-gnu binutils-aarch64-linux-gnu gawk cpio"
		echo "Fedora:        sudo dnf install git gh python3 android-tools gcc-aarch64-linux-gnu binutils-aarch64-linux-gnu gawk cpio"
		return 1
	fi
	gh auth status >/dev/null 2>&1 || { echo "GitHub non collegato: esegui 'gh auth login' e rilancia"; return 1; }
	echo "Strumenti ok."
}

push_repo() {
	[ -d .git ] || { git init -q -b main; git config user.email >/dev/null || git config user.email "miami@localhost"; git config user.name >/dev/null || git config user.name "miami"; }
	git add -A
	git diff --cached --quiet || git commit -q -m "miami: update"
	if ! git remote get-url origin >/dev/null 2>&1; then
		# Non tocco repo che esistono gia' (magari tuoi, con altra storia): scelgo il primo nome libero.
		local owner name n=1
		owner=$(gh api user -q .login)
		name=$REPO_NAME
		while gh repo view "$owner/$name" >/dev/null 2>&1; do
			n=$((n + 1)); name="$REPO_NAME-$n"
			[ "$n" -le 20 ] || { echo "Troppi repo con questo nome: imposta REPO_NAME=altro"; return 1; }
		done
		echo "Creo il repo GitHub pubblico '$owner/$name' (i repo pubblici hanno i minuti macOS gratis)..."
		gh repo create "$owner/$name" --public --source . --remote origin --push
	else
		git push -q origin HEAD:main
	fi
}

# Run piu' recente del workflow xnu per il commit $2 (aspetta fino a $3 tentativi da 5 s).
newest_run() {
	local id="" _
	for _ in $(seq 1 "$3"); do
		id=$(gh run list -R "$1" -w xnu.yml -L 20 --json databaseId,headSha -q "map(select(.headSha==\"$2\"))|sort_by(.databaseId)|last|.databaseId // empty" 2>/dev/null || true)
		[ -n "$id" ] && [ "$id" != null ] && break
		sleep 5
	done
	echo "$id"
}

stage_kernel() {
	STAGE=kernel
	local out=ci/veux-kernel/kernel.development.veux.unstripped
	if [ -n "${KERNEL:-}" ]; then echo "Uso il kernel indicato: $KERNEL"; return 0; fi
	local phash
	phash=$(cat xnu/patches/* | sha256sum | cut -d' ' -f1)
	if [ -f "$out" ] && [ "${FORCE_KERNEL:-0}" != 1 ] && [ "$(cat ci/veux-kernel/.patches-hash 2>/dev/null)" = "$phash" ]; then
		echo "Kernel gia' presente e aggiornato ($out). FORCE_KERNEL=1 per ricompilare."
		return 0
	fi
	[ -f "$out" ] && echo "Le patch del kernel sono cambiate dall'ultima compilazione: ricompilo."
	push_repo
	local repo sha id attempt concl
	repo=$(gh repo view --json nameWithOwner -q .nameWithOwner)
	sha=$(git rev-parse HEAD)
	# Il push di xnu/patches avvia da solo una run (stesso gruppo di concorrenza: una run manuale in piu'
	# verrebbe annullata). Quindi prima aspetto quella; solo se non compare ne avvio una io.
	id=$(newest_run "$repo" "$sha" 12)
	if [ -z "$id" ]; then
		echo "Nessuna run automatica dal push: ne avvio una a mano."
		# Subito dopo il push GitHub puo' non conoscere ancora il workflow: riprovo per un minuto.
		for _ in 1 2 3 4 5 6; do
			gh workflow run xnu.yml -R "$repo" --ref main && break
			echo "workflow non ancora registrato, riprovo tra 10 secondi..."; sleep 10
		done
		id=$(newest_run "$repo" "$sha" 12)
	fi
	[ -n "$id" ] || { echo "Non trovo la run su GitHub: guarda la scheda Actions del repo (https://github.com/$repo/actions)."; return 1; }
	echo "Compilazione su GitHub, circa 15 minuti. Run $id: https://github.com/$repo/actions/runs/$id"
	for attempt in 1 2 3 4; do
		if gh run watch "$id" -R "$repo" --exit-status >/dev/null; then
			break
		fi
		concl=$(gh run view "$id" -R "$repo" --json conclusion -q .conclusion 2>/dev/null || true)
		if [ "$concl" = cancelled ] && [ "$attempt" -lt 4 ]; then
			echo "La run $id e' stata annullata da GitHub (un'altra run piu' recente la sostituisce): seguo quella."
			sleep 15
			id=$(newest_run "$repo" "$sha" 6)
			[ -n "$id" ] || { echo "Nessuna run successiva trovata."; return 1; }
			continue
		fi
		echo "La compilazione e' fallita (esito: ${concl:-sconosciuto}). Ultime righe dell'errore:"
		gh run view "$id" -R "$repo" --log-failed >logs/ultimo-errore.txt 2>&1 || true
		# prima i veri errori (le ultime righe sono quasi sempre solo avvisi), poi la coda
		grep -E ' error:|\*\*\* \[' logs/ultimo-errore.txt | sed -E 's/^[^\t]*\t[^\t]*\t[0-9TZ:.-]+ //' | grep -v 'Error 2' | head -15 || true
		echo "(log completo: logs/ultimo-errore.txt)"
		return 1
	done
	rm -rf ci/veux-kernel
	gh run download "$id" -R "$repo" -n veux-kernel -D ci/veux-kernel
	[ -f "$out" ] || { echo "Artifact scaricato ma senza kernel.development.veux.unstripped:"; ls -l ci/veux-kernel; return 1; }
	echo "$phash" > ci/veux-kernel/.patches-hash
	# Una patch che non si applica viene saltata con un semplice avviso: la cerco nel log di compilazione.
	rm -rf ci/build-log
	if gh run download "$id" -R "$repo" -n xnu-build-log -D ci/build-log >/dev/null 2>&1; then
		if grep -ihE "skipping patch" ci/build-log/* | head -20 | grep .; then
			echo "ATTENZIONE: le patch elencate sopra NON sono state applicate (funzioni mancanti nel kernel)."
		else
			echo "Tutte le patch applicate."
		fi
	fi
	echo "Kernel scaricato: $out"
}

stage_assets() {
	STAGE=assets
	python3 tools/miami-assets.py
}

stage_image() {
	STAGE=image
	stage_assets
	local kernel=${KERNEL:-ci/veux-kernel/kernel.development.veux.unstripped}
	[ -f "$kernel" ] || { echo "Kernel non trovato ($kernel): esegui prima la fase kernel."; return 1; }
	python3 tools/mkadt.py shim/out/veux.adt --highmem
	local fw=${FW:-$HOME/veux/gpu} gpu=()
	if [ "${GPU:-1}" != 0 ]; then
		[ -f "$fw/a630_sqe.fw" ] && [ -f "$fw/a615_zap.mdt" ] ||
			{ echo "Manca il firmware GPU: dalla recovery lancia  bash tools/miami-fw.sh  (oppure GPU=0)"; exit 1; }
		gpu=(--gpufw "$fw/a630_sqe.fw" --zapfw "$fw/a615_zap.mdt")
	fi
	python3 tools/mkpayload.py "$kernel" shim/out/veux.adt shim/out/payload.bin \
		--logo research/ipsw-x/applelogo.im4p --cmdline "$CMDLINE" "${gpu[@]}"
	(cd shim && SHIM_SCREEN=$SHIM_SCREEN ./build.sh ../shim/out/payload.bin)
	# Verifica: il payload deve stare dentro il ramdisk del boot image.
	python3 tools/mkbootv3.py --verify shim/out/shim-boot.img shim/out/payload.bin
}

stage_boot() {
	STAGE=boot
	[ -f shim/out/shim-boot.img ] || { echo "Manca shim/out/shim-boot.img: esegui prima la fase image."; return 1; }
	echo "Metti il telefono in fastboot (Power + Volume giu') e collegalo. Aspetto..."
	for _ in $(seq 1 60); do fastboot devices | grep -q fastboot && break; sleep 2; done
	fastboot devices | grep -q fastboot || { echo "Nessun telefono in fastboot."; return 1; }
	echo "fastboot boot (non scrive nulla sul telefono)..."
	fastboot boot shim/out/shim-boot.img
	echo "Fatto: guarda lo schermo. Il primo avvio di un root nuovo resta sul logo Apple per 20-25 minuti."
}

case "${1:-all}" in
	check) stage_check ;;
	kernel) stage_check; stage_kernel ;;
	image) stage_check; stage_image ;;
	boot) stage_boot ;;
	assets) stage_assets ;;
	all) stage_check; stage_assets; stage_kernel; stage_image; stage_boot ;;
	*) echo "uso: $0 [all|check|assets|kernel|image|boot]"; exit 2 ;;
esac
STAGE=finito
echo "=== fine ==="
