# Paginación x86 inicial

La etapa actual usa un directorio estático y 16 tablas estáticas para mapear
identidad los primeros 64 MiB. La página virtual cero queda ausente para que
los accesos nulos produzcan una excepción. `CR0.PG` y `CR0.WP` se activan al
cargar CR3.

`paging_map_page()` valida alineación, rango virtual y flags; `paging_unmap_page()`
retira un mapeo sin liberar su marco físico; `paging_get_mapping()` consulta
marco y flags. La API solo puede operar dentro del rango cubierto por las
tablas estáticas. Todavía no crea tablas dinámicas, no usa permisos de usuario,
no crea espacios de direcciones por proceso y no enlaza fallos de página con
una estrategia de recuperación.

Al arrancar, `paging_self_test()` verifica rechazos de argumentos inválidos,
remapea una página a un marco entregado por PMM, comprueba el alias escribiendo
y leyendo el mismo marco, lo desmapea y restaura el mapeo original. QEMU debe
mostrar `NOVA: paging self-test passed` antes de continuar la inicialización.
