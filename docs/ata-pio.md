# Controlador ATA PIO inicial

## Interfaz

`drivers/ata.h` expone hasta cuatro dispositivos IDE, lectura de un sector de
512 bytes y escritura de un sector. Los índices corresponden a canal primario
maestro/esclavo y canal secundario maestro/esclavo. `ata_init()` ejecuta
IDENTIFY DEVICE y conserva modelo y capacidad LBA28.

## Errores y concurrencia

Las esperas tienen límite y verifican los bits de error y fallo del dispositivo.
Las transferencias son síncronas. El controlador conserva el estado de IF,
desactiva interrupciones durante cada transacción y las restaura al terminar,
evitando que el cambio de tarea intercale accesos al mismo canal IDE.

La caché contiene ocho sectores y usa reemplazo LRU aproximado. Las escrituras
se envían al dispositivo y ejecutan FLUSH antes de confirmar; las copias que ya
estaban en caché se actualizan después de una escritura correcta.

## Alcance

Esta versión cubre discos ATA PIO con direccionamiento LBA28. Rechaza firmas
ATAPI y no implementa IDENTIFY EXT, LBA48, DMA, SATA/AHCI, particiones ni FAT.
La orden `disk` solo informa dispositivos detectados; no expone escritura de
sectores desde la shell. La siguiente etapa debe leer y validar MBR y montar
FAT32 sobre esta interfaz de bloques antes de conectar el VFS.
