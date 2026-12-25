# Contexto de interrupción y planificador x86

## Contrato del marco

`kernel/isr.asm` crea el marco con `pusha`, seguido por el número de
interrupción y el código de error que insertan los stubs. En memoria, desde
el puntero entregado a `interrupt_handler`, el orden es:

`edi, esi, ebp, esp, ebx, edx, ecx, eax, int_no, err_code, eip, cs, eflags`.

La estructura `nova_cpu_context_t` de `kernel/process.h` debe conservar ese
orden. El stub común acepta el puntero que devuelve el handler como marco de
reanudación. Así, `popa` e `iretd` restauran los registros y la instrucción de
cualquier pila seleccionada.

## Pilas y planificación

Cada tarea creada recibe una pila de kernel estática de 4 KiB y un marco
inicial compatible con el stub de interrupción. El proceso 0 representa el
flujo de arranque y su primer marco se guarda cuando llega el primer tick.
Desde entonces, IRQ0 rota entre las tareas listas, incluido el proceso 0.
Si una función de tarea retorna, la dirección de retorno termina la tarea y
el siguiente tick selecciona otra tarea.

El cambio ocurre únicamente al regresar de IRQ0. No se cambia de tarea en la
mitad del handler ni se reemplaza la pila mientras C todavía la usa. Todas las
tareas siguen en modo kernel y comparten el espacio de direcciones; es
multitarea preventiva de tareas del kernel, sin aislamiento de usuario.

## Límites actuales

- Las pilas son estáticas y no tienen guard pages ni crecimiento dinámico.
- No hay sincronización para secciones críticas compartidas.
- Las prioridades se almacenan, pero el algoritmo actual usa turnos simples.
- El retorno de tarea termina la tarea, pero todavía no hay gestión de objetos
  ni liberación dinámica de sus recursos.
- No hay cambio de espacio de direcciones ni separación kernel/usuario.

Estas restricciones deben resolverse antes de considerar estable el
planificador para aplicaciones generales. La siguiente línea de desarrollo
puede retomar almacenamiento con un controlador ATA PIO y FAT, conservando
este contrato de interrupción.
