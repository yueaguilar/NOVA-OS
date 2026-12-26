# PMM x86 de 32 bits

## Contrato

El PMM limita su mapa a 512 MiB y páginas de 4 KiB. `managed_bitmap` indica
qué marcos aparecen como utilizables en el mapa Multiboot; `bitmap` registra
marcos ocupados; `reserved_bitmap` distingue memoria permanente del kernel y
del arranque de marcos que se pueden devolver con `pmm_free_frame()`.
`pmm_total_bytes()` cuenta memoria administrable, `pmm_used_bytes()` incluye
marcos asignados y reservas permanentes, y `pmm_free_bytes()` es su diferencia.

Las regiones utilizables solo incorporan páginas completas. Las otras regiones
Multiboot nunca se agregan al bitmap administrable. Se reservan el primer MiB,
la imagen del kernel, la estructura Multiboot, el mapa de memoria, módulos y
tablas, command line, nombre del bootloader, tabla de drives, datos APM/VBE,
tablas de símbolos y framebuffer cuando los flags correspondientes están
presentes. Si el mapa está mal formado se usa `mem_upper` solo cuando su flag
está presente; sin mapa válido ni fallback el PMM queda sin marcos asignables.

La asignación y liberación desactivan interrupciones mientras cambian los
bitmaps y estadísticas, evitando que el timer expulse una tarea a mitad de la
operación. No cubre SMP; antes de habilitar múltiples CPU se requiere un lock
apropiado.

## Pruebas

`make test-pmm` compila un harness host aislado y ejecuta:

- Mapa usable con hueco reservado y estadísticas.
- Asignaciones contiguas, únicas y solo en marcos administrables.
- Protección de kernel, módulos, cadenas, framebuffer y datos de firmware.
- Liberación desalineada, doble liberación y liberación de reservas.
- Agotamiento completo y reutilización de marcos liberados.
- Mapa Multiboot malformado con fallback `mem_upper` y puntero nulo.

El harness usa direcciones Multiboot de 32 bits en memoria host de baja
dirección y desactiva únicamente el código de `cli` mediante
`NOVA_PMM_HOST_TEST`. La compilación del kernel conserva el camino x86 real.
