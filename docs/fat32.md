# FAT32 de solo lectura

El módulo `filesystem/fat32.c` monta el primer volumen FAT32 encontrado en
discos ATA. Acepta particiones MBR tipo `0x0B` y `0x0C`, o un volumen FAT32 que
empiece directamente en LBA 0. Comprueba la firma de arranque, tamaño de sector,
geometría, límites de partición y capacidad de la FAT antes de publicar el
montaje.

La shell y el VFS usan el volumen montado para `ls`, `cd`, `pwd` y `cat`. La
navegación y búsqueda de nombres compara sin distinguir mayúsculas y admite
nombres cortos 8.3. `cat` lee cadenas de clústeres con límites para detectar
ciclos o referencias fuera del volumen. `mkdir`, `touch` y `rm` siguen
disponibles en el VFS temporal, pero no escriben en FAT32.

Todavía faltan nombres largos VFAT, GPT, subparticiones dentro de contenedores
extendidos, escrituras FAT, actualización de asignación y pruebas con imágenes
de disco variadas. El montaje es síncrono y depende del controlador ATA PIO.

La compilación desactiva `-fpredictive-commoning` porque GCC 16 del entorno
actual sufre un fallo interno durante ese pase al compilar los recorridos de
FAT y del VFS; las demás optimizaciones `-O2` permanecen habilitadas.
