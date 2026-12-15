# Motorola Edge 30 Neo (miami): v2 sulla base IOS-veux con Metal

Base: IOS-veux-main (dicembre 2026). Aggiunte per il miami: shim (header v3), RAM in `tools/mkadt.py`,
`xnu/patches/0022-miami.patch` (touch Goodix su SPI, ricerca di userdata sui LUN 0-7), script `tools/miami-*`.
Spento perche' e' hardware del Redmi: vibrazione, batteria/carica, BT, modem/Wi-Fi, luminosita', flip del display.
NON premere Volume su + Volume giu' insieme: accende la torcia del Redmi, su pin non verificati nel miami.

Stato: non compilato e non provato sul telefono. Il touch SPI e' quello che funzionava nel progetto precedente.

## Passo 1: kernel nuovo, root che hai gia' (non scrive nulla)
    bash tools/miami-fw.sh          # telefono nella recovery, ADB attivo
    ./tools/miami-auto.sh           # poi in fastboot
    (se lo schermo resta nero: GPU=0 ./tools/miami-auto.sh image && ./tools/miami-auto.sh boot)

## Passo 2: root nuovo con il plug-in Metal (CANCELLA i dati di iOS)
    SDK=/percorso/iPhoneOS16.5.sdk AUDIO=0 BLUETOOL=0 SYSTEM_APPS=1 bash tools/build-ios-root.sh . OS.dmg SYSTEMOS.dmg APPOS.dmg ~/veux/out-v2
    fastboot -S 512M flash userdata ~/veux/out-v2/ios16-root.simg
    ./tools/miami-auto.sh boot
Prerequisiti (apfs-fuse, SDK): README.md, passi 1, 2 e 5. NON seguire il passo 6 del README per il boot (flasha boot_b).
