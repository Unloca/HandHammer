<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE TS>
<TS version="2.1" language="es_ES">
<context>
    <name>AgentLoop</name>
    <message>
        <source>

(Answer truncated because the model&apos;s length limit was reached)</source>
        <translation>

(Respuesta truncada porque se alcanzó el límite de longitud del modelo)</translation>
    </message>
    <message>
        <source>

(Answer interrupted by the content safety policy)</source>
        <translation>

(Respuesta interrumpida por la política de seguridad de contenido)</translation>
    </message>
    <message>
        <source>Continue the unfinished task: verify current progress and existing evidence first, then keep going; do not redo completed work.</source>
        <translation>Continúa la tarea pendiente: verifica primero el progreso actual y la evidencia existente, y luego sigue; no repitas el trabajo ya hecho.</translation>
    </message>
    <message>
        <source>Canceled: the certificate fingerprint of the first connection was not trusted, so the request was not sent.</source>
        <translation>Cancelado: no se confió en la huella del certificado de la primera conexión, así que la solicitud no se envió.</translation>
    </message>
    <message>
        <source>Aborted: the certificate fingerprint was not updated, so this request was not sent.</source>
        <translation>Abortado: no se actualizó la huella del certificado, así que esta solicitud no se envió.</translation>
    </message>
    <message>
        <source>This answer has been running for %1 hours (including time spent waiting for confirmation); wrapping up with the results so far</source>
        <translation>Esta respuesta lleva %1 horas en curso (incluida la espera de confirmaciones); se cierra con los resultados disponibles</translation>
    </message>
    <message>
        <source>The daily active-time limit has been reached (%1 minutes)</source>
        <translation>Se alcanzó el límite diario de tiempo activo (%1 minutos)</translation>
    </message>
    <message>
        <source>The daily tool-call round limit has been reached (%1 rounds)</source>
        <translation>Se alcanzó el límite diario de rondas de llamadas a herramientas (%1 rondas)</translation>
    </message>
    <message>
        <source>Insufficient daily input-token budget (used %1 / %2; estimated %3 this round)</source>
        <translation>Presupuesto diario de tokens de entrada insuficiente (usados %1 / %2; estimado %3 en esta ronda)</translation>
    </message>
    <message>
        <source>Over 90% of the daily input-token budget is used; asking the model to converge</source>
        <translation>Se ha usado más del 90 % del presupuesto diario de tokens de entrada; se pide al modelo que converja</translation>
    </message>
    <message>
        <source>The tool call round limit has been reached (%1 rounds)</source>
        <translation>Se alcanzó el límite de rondas de llamadas a herramientas (%1 rondas)</translation>
    </message>
    <message>
        <source>This answer has used up its input token budget (%1)</source>
        <translation>Esta respuesta ha agotado su presupuesto de tokens de entrada (%1)</translation>
    </message>
    <message>
        <source>Tool call rounds are close to the limit; asking the model to converge and conclude</source>
        <translation>Las rondas de llamadas a herramientas se acercan al límite; se pide al modelo que converja y concluya</translation>
    </message>
    <message>
        <source>Used %1 tool-call rounds; prompting the model to assess whether it can answer now</source>
        <translation>Se han usado %1 rondas de llamadas a herramientas; se pide al modelo que evalúe si ya puede responder</translation>
    </message>
    <message>
        <source>This answer has used %1% of the input budget; prompting the model to converge</source>
        <translation>Esta respuesta ha usado el %1 % del presupuesto de entrada; se pide al modelo que converja</translation>
    </message>
    <message>
        <source>The call budget has been reached; waiting for confirmation to continue</source>
        <translation>Se alcanzó el presupuesto de llamadas; esperando confirmación para continuar</translation>
    </message>
    <message>
        <source>Budget extended (+%1 rounds); continuing</source>
        <translation>Presupuesto ampliado (+%1 rondas); continuando</translation>
    </message>
    <message>
        <source>The budget limit (%1) was reached and no closing summary could be generated.</source>
        <translation>Se alcanzó el límite de presupuesto (%1) y no se pudo generar un resumen de cierre.</translation>
    </message>
    <message>
        <source>

&gt; Run budget reached (%1). The following is the automatic wrap-up note.

</source>
        <translation>

&gt; Se alcanzó el presupuesto de ejecución (%1). A continuación, la nota de cierre automática.

</translation>
    </message>
    <message>
        <source>Run budget reached; generating a wrap-up answer…</source>
        <translation>Presupuesto de ejecución alcanzado; generando una respuesta de cierre…</translation>
    </message>
    <message>
        <source>The context exceeded the model window; trimmed the earliest content and retried</source>
        <translation>El contexto superaba la ventana del modelo; se recortó el contenido más antiguo y se reintentó</translation>
    </message>
    <message>
        <source>%1 (retried %2 times)</source>
        <translation>%1 (reintentado %2 veces)</translation>
    </message>
    <message>
        <source>Request failed (%1), retrying in %2 s (%3/%4)</source>
        <translation>La solicitud falló (%1); reintentando en %2 s (%3/%4)</translation>
    </message>
    <message>
        <source>The context still exceeds the model window: attach fewer files or less selected text, or set &quot;Context window&quot; in the model settings to the real window size</source>
        <translation>El contexto sigue superando la ventana del modelo: adjunte menos archivos o menos texto seleccionado, o ajuste «Ventana de contexto» en los ajustes del modelo según la ventana real</translation>
    </message>
    <message>
        <source>The API returned an unknown error</source>
        <translation>La API devolvió un error desconocido</translation>
    </message>
    <message>
        <source>The model output fell into a repetition loop and this round was aborted (retry or switch to another model)</source>
        <translation>La salida del modelo entró en un bucle de repetición y se abortó esta ronda (reintente o cambie de modelo)</translation>
    </message>
    <message>
        <source>Tool call arguments are too large (%1, over %2 KB); aborted</source>
        <translation>Los argumentos de la llamada a herramienta son demasiado grandes (%1, más de %2 KB); abortado</translation>
    </message>
    <message>
        <source>Unknown tool</source>
        <translation>Herramienta desconocida</translation>
    </message>
    <message>
        <source>The connection was interrupted before the answer was complete</source>
        <translation>La conexión se interrumpió antes de completar la respuesta</translation>
    </message>
    <message>
        <source>The response contains no usable content</source>
        <translation>La respuesta no contiene contenido utilizable</translation>
    </message>
    <message>
        <source>Tool calls still arrived during the wrap-up phase; ignored</source>
        <translation>Llegaron llamadas a herramientas durante la fase de cierre; se ignoraron</translation>
    </message>
    <message>
        <source>Model output was truncated; tool arguments may be incomplete</source>
        <translation>La salida del modelo se truncó; los argumentos de la herramienta pueden estar incompletos</translation>
    </message>
    <message>
        <source>The output was truncated at the length limit; the incomplete file rewrite was discarded and the model is being asked to retry with patches</source>
        <translation>La salida se truncó por el límite de longitud; se descartó la reescritura de archivo incompleta y se pide al modelo que reintente con parches</translation>
    </message>
    <message>
        <source>The model output was truncated at the length limit and the incomplete file rewrite was discarded. Split the changes into smaller ones, or switch to a model with a higher output limit.</source>
        <translation>La salida del modelo se truncó por el límite de longitud y la reescritura de archivo quedó incompleta, así que se descartó. Divida los cambios en partes más pequeñas o use un modelo con un límite de salida mayor.</translation>
    </message>
    <message>
        <source>Blocked the whole-file rewrite of %1; asking the model to use apply_patch instead</source>
        <translation>Se bloqueó la reescritura completa de %1; se pide al modelo que use apply_patch</translation>
    </message>
    <message>
        <source>The model insisted on rewriting the large file %1 in full, so it was discarded. Ask it to edit in chunks with apply_patch.</source>
        <translation>El modelo insistió en reescribir por completo el archivo grande %1, así que se descartó. Pídale que edite por bloques con apply_patch.</translation>
    </message>
    <message>
        <source>The model wrote a tool call as plain text; tool_calls is missing</source>
        <translation>El modelo escribió la llamada a herramienta como texto; falta tool_calls</translation>
    </message>
    <message>
        <source>The tool call budget is used up and the model could not produce a closing summary. Check the tool execution log above.</source>
        <translation>Se agotó el presupuesto de llamadas a herramientas y el modelo no pudo producir un resumen de cierre. Revise el registro de ejecución de herramientas de arriba.</translation>
    </message>
    <message>
        <source>Generation stalled for more than %1 s</source>
        <translation>La generación se interrumpió durante más de %1 s</translation>
    </message>
    <message>
        <source>The response data is too large (over %1 MB)</source>
        <translation>Los datos de la respuesta son demasiado grandes (más de %1 MB)</translation>
    </message>
    <message>
        <source>Failed to parse the response</source>
        <translation>Error al analizar la respuesta</translation>
    </message>
    <message>
        <source>Arguments are not a JSON object</source>
        <translation>Los argumentos no son un objeto JSON</translation>
    </message>
    <message>
        <source>Running tool: %1</source>
        <translation>Ejecutando herramienta: %1</translation>
    </message>
    <message>
        <source>Running %1 asynchronous tools in parallel…</source>
        <translation>Ejecutando %1 herramientas asíncronas en paralelo…</translation>
    </message>
    <message>
        <source>Running %1 read-only tools in parallel…</source>
        <translation>Ejecutando %1 herramientas de solo lectura en paralelo…</translation>
    </message>
    <message>
        <source>Several rounds of tool calls made no progress; asking the model to answer from the results so far</source>
        <translation>Varias rondas de llamadas a herramientas no aportaron avances; se pide al modelo que responda con los resultados disponibles</translation>
    </message>
    <message>
        <source>Repeated reads or repeated failures detected; asking the model to answer from the results so far</source>
        <translation>Se detectaron lecturas repetidas o fallos repetidos; se pide al modelo que responda con los resultados disponibles</translation>
    </message>
    <message>
        <source>Waiting for the model…</source>
        <translation>Esperando al modelo…</translation>
    </message>
    <message>
        <source>The wrap-up answer timed out (over %1 seconds); the current result was kept.</source>
        <translation>La respuesta de cierre agotó el tiempo (más de %1 segundos); se conservó el resultado actual.</translation>
    </message>
    <message>
        <source>Tool call timed out (no reply within %1 seconds)</source>
        <translation>Se agotó el tiempo de espera de la llamada a la herramienta (sin respuesta en %1 segundos)</translation>
    </message>
    <message>
        <source>Tools were still running when the active-time limit was reached; wrapped up and kept the current result.</source>
        <translation>Las herramientas seguían en ejecución al alcanzar el límite de tiempo activo; se cerró y se conservó el resultado actual.</translation>
    </message>
    <message>
        <source>The cumulative active-time limit has been reached (%1 minutes)</source>
        <translation>Se alcanzó el límite acumulado de tiempo activo (%1 minutos)</translation>
    </message>
    <message>
        <source>The active-time limit was reached and no wrap-up note could be generated; the current result was kept.</source>
        <translation>Se alcanzó el límite de tiempo activo y no se pudo generar la nota de cierre; se conservó el resultado actual.</translation>
    </message>
</context>
<context>
    <name>AiCommandDialog</name>
    <message>
        <source>The AI asks to run a command</source>
        <translation>La IA solicita ejecutar un comando</translation>
    </message>
    <message>
        <source>The AI assistant asks to run a command on this machine:</source>
        <translation>El asistente de IA solicita ejecutar un comando en este equipo:</translation>
    </message>
    <message>
        <source>Program: %1
Working directory: %2</source>
        <translation>Programa: %1
Directorio de trabajo: %2</translation>
    </message>
    <message>
        <source>Low</source>
        <translation>Baja</translation>
    </message>
    <message>
        <source>Medium</source>
        <translation>Media</translation>
    </message>
    <message>
        <source>High</source>
        <translation>Alta</translation>
    </message>
    <message>
        <source>Risk: %1</source>
        <translation>Riesgo: %1</translation>
    </message>
    <message>
        <source>Risk: %1 — %2</source>
        <translation>Riesgo: %1 — %2</translation>
    </message>
    <message>
        <source>Model note: %1</source>
        <translation>Nota del modelo: %1</translation>
    </message>
    <message>
        <source>Command:</source>
        <translation>Comando:</translation>
    </message>
    <message>
        <source>The command does not go through a shell and runs with the current user&apos;s privileges. Check what it does before running it; press Ctrl+Enter to run (Enter does not run it).</source>
        <translation>El comando no pasa por el shell y se ejecuta con los privilegios del usuario actual. Compruebe qué hace antes de ejecutarlo; pulse Ctrl+Enter para ejecutarlo (Intro no lo ejecuta).</translation>
    </message>
    <message>
        <source>For this run, the same command in the same directory is allowed automatically</source>
        <translation>Durante esta ejecución, el mismo comando en el mismo directorio se permite automáticamente</translation>
    </message>
    <message>
        <source>Allowed automatically only when the program name, all arguments and the working directory match exactly; git read-only subcommands (status, log, diff, show, etc.) are allowed by &quot;subcommand + same project directory&quot;, so different arguments still match, but options such as --exec-path, --git-dir or --output, or write subcommands such as commit, merge or push, still require the exact command. Python scripts inside the project are remembered by &quot;script path + file contents&quot;, so other arguments still match, and the script must be confirmed again after it changes; python -m pytest / -m unittest are remembered per module, so other test arguments still match. The entries expire when you switch or close the project.</source>
        <translation>Se permite automáticamente solo si el nombre del programa, todos los argumentos y el directorio de trabajo coinciden exactamente; los subcomandos git de solo lectura (status, log, diff, show, etc.) se permiten por «subcomando + mismo directorio de proyecto», así que otros argumentos también coinciden, pero opciones como --exec-path, --git-dir o --output, o subcomandos de escritura como commit, merge o push, siguen exigiendo el comando exacto. Los scripts de Python del proyecto se recuerdan por «ruta del script + contenido del archivo», así que otros argumentos también se permiten, y hay que confirmarlos de nuevo si el script cambia; python -m pytest / -m unittest se recuerdan por módulo, así que otros argumentos de prueba también se permiten. Las entradas dejan de valer al cambiar de proyecto o al cerrarlo.</translation>
    </message>
    <message>
        <source>Allow permanently (removable from &quot;Command allow list...&quot; in the AI menu)</source>
        <translation>Permitir de forma permanente (se puede eliminar desde «Lista de comandos permitidos...» en el menú de IA)</translation>
    </message>
    <message>
        <source>This program runs scripts or build files from the project, so the same command line may behave differently after the repository changes; it can only be allowed automatically within this session.</source>
        <translation>Este programa ejecuta scripts o archivos de compilación del proyecto, por lo que la misma línea de comando puede comportarse de forma distinta si cambia el repositorio; solo puede permitirse automáticamente durante esta sesión.</translation>
    </message>
    <message>
        <source>Saved to the local configuration and valid long-term; it expires automatically after 30 days without use. git read-only subcommand entries are allowed per subcommand; the actual granularity is visible in &quot;Command allow list...&quot;.</source>
        <translation>Se guarda en la configuración local y es válida a largo plazo; caduca automáticamente tras 30 días sin uso. Las entradas de subcomandos git de solo lectura se permiten por subcomando; el detalle real se ve en «Lista de comandos permitidos...».</translation>
    </message>
    <message>
        <source>Run (Ctrl+Enter)</source>
        <translation>Ejecutar (Ctrl+Enter)</translation>
    </message>
    <message>
        <source>Cancel (Esc)</source>
        <translation>Cancelar (Esc)</translation>
    </message>
</context>
<context>
    <name>AiController</name>
    <message>
        <source>AI request</source>
        <translation>Solicitud de IA</translation>
    </message>
    <message>
        <source>Before AI request: %1</source>
        <translation>Antes de la solicitud de IA: %1</translation>
    </message>
    <message>
        <source>Preparing the workspace checkpoint…</source>
        <translation>Preparando el punto de control del espacio de trabajo…</translation>
    </message>
    <message>
        <source>Failed to create the workspace checkpoint: %1</source>
        <translation>No se pudo crear el punto de control del espacio de trabajo: %1</translation>
    </message>
    <message>
        <source>Workspace checkpoint created: %1</source>
        <translation>Punto de control del espacio de trabajo creado: %1</translation>
    </message>
    <message>
        <source>The change suggested by the AI has no file path</source>
        <translation>El cambio sugerido por la IA no tiene ruta de archivo</translation>
    </message>
    <message>
        <source>The change suggested by the AI has an invalid path: %1</source>
        <translation>El cambio sugerido por la IA tiene una ruta no válida: %1</translation>
    </message>
    <message>
        <source>%1 has unsaved changes in the editor and was skipped. Save or discard the changes and retry</source>
        <translation>%1 tiene cambios sin guardar en el editor y se omitió. Guarde o descarte los cambios y vuelva a intentarlo</translation>
    </message>
    <message>
        <source>Ignored the whole-file rewrite of %1 (%2 lines → %3 lines): for large files, edit in chunks with apply_patch</source>
        <translation>Se ignoró la reescritura completa de %1 (%2 líneas → %3 líneas): en archivos grandes, edite por bloques con apply_patch</translation>
    </message>
    <message>
        <source>The change suggested by the AI matches the current content; nothing to apply: %1</source>
        <translation>El cambio sugerido por la IA coincide con el contenido actual; no hay nada que aplicar: %1</translation>
    </message>
    <message>
        <source>Discarded the change suggested by the AI: %1</source>
        <translation>Se descartó el cambio sugerido por la IA: %1</translation>
    </message>
    <message>
        <source>Applied the change suggested by the AI: %1</source>
        <translation>Se aplicó el cambio sugerido por la IA: %1</translation>
    </message>
    <message>
        <source>Applied the AI change: %1 (undo with Ctrl+Z, or roll it back from &quot;Edit history&quot;)</source>
        <translation>Se aplicó el cambio de la IA: %1 (deshaga con Ctrl+Z o vuelva atrás desde «Historial de cambios»)</translation>
    </message>
    <message>
        <source>The deletion suggested by the AI has no file path</source>
        <translation>La eliminación sugerida por la IA no tiene ruta de archivo</translation>
    </message>
    <message>
        <source>The deletion suggested by the AI has an invalid path: %1</source>
        <translation>La eliminación sugerida por la IA tiene una ruta no válida: %1</translation>
    </message>
    <message>
        <source>Cannot delete %1: the file does not exist or is not a regular file</source>
        <translation>No se puede eliminar %1: el archivo no existe o no es un archivo normal</translation>
    </message>
    <message>
        <source>%1 has unsaved changes in the editor, so the deletion was skipped. Save or discard the changes first</source>
        <translation>%1 tiene cambios sin guardar en el editor, así que se omitió la eliminación. Guarde o descarte los cambios primero</translation>
    </message>
    <message>
        <source>This interface does not support deleting files</source>
        <translation>Esta interfaz no permite eliminar archivos</translation>
    </message>
    <message>
        <source>Delete %1?

The file contents are recorded in &quot;Edit history&quot;, so they can be restored later.</source>
        <translation>¿Eliminar %1?

El contenido del archivo se guarda en el «Historial de cambios», así que podrá restaurarse más adelante.</translation>
    </message>
    <message>
        <source>Delete file</source>
        <translation>Eliminar archivo</translation>
    </message>
    <message>
        <source>Discarded the deletion: %1</source>
        <translation>Se descartó la eliminación: %1</translation>
    </message>
    <message>
        <source>Failed to delete: %1</source>
        <translation>Error al eliminar: %1</translation>
    </message>
    <message>
        <source>Deleted %1 (can be rolled back from &quot;Edit history&quot;)</source>
        <translation>Se eliminó %1 (se puede revertir desde «Historial de cambios»)</translation>
    </message>
    <message>
        <source>There are no changes to apply</source>
        <translation>No hay cambios que aplicar</translation>
    </message>
    <message>
        <source>Missing file path</source>
        <translation>Falta la ruta del archivo</translation>
    </message>
    <message>
        <source>Invalid path: %1</source>
        <translation>Ruta no válida: %1</translation>
    </message>
    <message>
        <source>The same file was changed more than once: %1</source>
        <translation>El mismo archivo se modificó más de una vez: %1</translation>
    </message>
    <message>
        <source>%1 does not exist and cannot be deleted</source>
        <translation>%1 no existe y no se puede eliminar</translation>
    </message>
    <message>
        <source>%1 has unsaved changes in the editor; the deletion was skipped</source>
        <translation>%1 tiene cambios sin guardar en el editor; se omitió la eliminación</translation>
    </message>
    <message>
        <source>%1 is over %2 lines; edit it in chunks with apply_patch</source>
        <translation>%1 supera las %2 líneas; edítelo por bloques con apply_patch</translation>
    </message>
    <message>
        <source>%1 is not a text file; the rewrite was refused</source>
        <translation>%1 no es un archivo de texto; se rechazó la reescritura</translation>
    </message>
    <message>
        <source>%1 has unsaved changes in the editor; save them first</source>
        <translation>%1 tiene cambios sin guardar en el editor; guárdelos primero</translation>
    </message>
    <message>
        <source>Canceled this multi-file change (no file was written):
%1</source>
        <translation>Se canceló este cambio de varios archivos (no se escribió ningún archivo):
%1</translation>
    </message>
    <message>
        <source>The change suggested by the AI matches the current content; nothing to apply</source>
        <translation>El cambio sugerido por la IA coincide con el contenido actual; no hay nada que aplicar</translation>
    </message>
    <message>
        <source>The change matches the current content; nothing to apply</source>
        <translation>El cambio coincide con el contenido actual; no hay nada que aplicar</translation>
    </message>
    <message>
        <source>  %1    +%2 -%3%4</source>
        <translation>  %1    +%2 -%3%4</translation>
    </message>
    <message>
        <source>(deleted)</source>
        <translation>(eliminado)</translation>
    </message>
    <message>
        <source>(new)</source>
        <translation>(nuevo)</translation>
    </message>
    <message>
        <source>The AI suggests changing %1 files at once:

%2

Once confirmed, all of them are written at the same time.</source>
        <translation>La IA propone modificar %1 archivos a la vez:

%2

Una vez confirmado, se escribirán todos a la vez.</translation>
    </message>
    <message>
        <source>Apply AI changes</source>
        <translation>Aplicar cambios de la IA</translation>
    </message>
    <message>
        <source>Discarded the multi-file change suggested by the AI (%1 files)</source>
        <translation>Se descartó el cambio de varios archivos sugerido por la IA (%1 archivos)</translation>
    </message>
    <message>
        <source>The user canceled the apply</source>
        <translation>El usuario canceló la aplicación</translation>
    </message>
    <message>
        <source>The file still exists</source>
        <translation>El archivo sigue existiendo</translation>
    </message>
    <message>
        <source>Failed to write %1; rolled back every change from this operation: %2</source>
        <translation>Error al escribir %1; se revirtieron todos los cambios de esta operación: %2</translation>
    </message>
    <message>
        <source>Write failed</source>
        <translation>Error de escritura</translation>
    </message>
    <message>
        <source>Applied the AI changes to %1 files (roll the whole set back from the edit history)</source>
        <translation>Se aplicaron los cambios de la IA en %1 archivos (puede revertirlos todos desde el historial de cambios)</translation>
    </message>
    <message>
        <source>Applied AI changes: %1 files</source>
        <translation>Cambios de la IA aplicados: %1 archivos</translation>
    </message>
    <message>
        <source>The snapshot for this change record is unavailable</source>
        <translation>La instantánea de este registro de cambio no está disponible</translation>
    </message>
    <message>
        <source>Rollback failed; every rollback from this operation was undone:
%1</source>
        <translation>Error al revertir; se deshicieron todas las reversiones de esta operación:
%1</translation>
    </message>
    <message>
        <source>The file contents already match the target version</source>
        <translation>El contenido del archivo ya coincide con la versión de destino</translation>
    </message>
    <message>
        <source>Rolled back the AI change: %1</source>
        <translation>Se revirtió el cambio de la IA: %1</translation>
    </message>
    <message>
        <source>Rolled back to the version before the change: %1 files</source>
        <translation>Se revirtió a la versión anterior al cambio: %1 archivos</translation>
    </message>
</context>
<context>
    <name>AiEditDialog</name>
    <message>
        <source>Change suggested by the AI</source>
        <translation>Cambio sugerido por la IA</translation>
    </message>
    <message>
        <source>File: %1    %2 line(s) added, %3 line(s) removed</source>
        <translation>Archivo: %1    %2 línea(s) añadida(s), %3 línea(s) eliminada(s)</translation>
    </message>
    <message>
        <source>Apply changes</source>
        <translation>Aplicar cambios</translation>
    </message>
    <message>
        <source>Discard</source>
        <translation>Descartar</translation>
    </message>
</context>
<context>
    <name>AiHistoryDialog</name>
    <message>
        <source>Edit history</source>
        <translation>Historial de cambios</translation>
    </message>
    <message>
        <source>Roll back to this version</source>
        <translation>Volver a esta versión</translation>
    </message>
    <message>
        <source>Clear</source>
        <translation>Borrar</translation>
    </message>
    <message>
        <source>Clear all</source>
        <translation>Borrar todo</translation>
    </message>
    <message>
        <source>Delete file</source>
        <translation>Eliminar archivo</translation>
    </message>
    <message>
        <source>Close</source>
        <translation>Cerrar</translation>
    </message>
    <message>
        <source>%1    %2    +%3 -%4    %5</source>
        <translation>%1    %2    +%3 -%4    %5</translation>
    </message>
    <message>
        <source>AI edit</source>
        <translation>Cambio de IA</translation>
    </message>
    <message>
        <source>Rollback</source>
        <translation>Reversión</translation>
    </message>
    <message>
        <source>Manual save</source>
        <translation>Guardado manual</translation>
    </message>
    <message>
        <source>No edit history yet</source>
        <translation>Aún no hay cambios registrados</translation>
    </message>
    <message>
        <source>Snapshot for this record is unavailable: %1 (content too large or already pruned)</source>
        <translation>La instantánea de este registro no está disponible: %1 (contenido demasiado grande o ya depurado)</translation>
    </message>
    <message>
        <source>Time: %1    File: %2    Change: %3 line(s) added, %4 line(s) removed</source>
        <translation>Hora: %1    Archivo: %2    Cambio: %3 línea(s) añadida(s), %4 línea(s) eliminada(s)</translation>
    </message>
    <message>
        <source>The snapshot of &quot;%1&quot; in this commit is unavailable, so the whole set cannot be rolled back.</source>
        <translation>La instantánea de «%1» en esta confirmación no está disponible, así que no se puede revertir todo el conjunto.</translation>
    </message>
    <message>
        <source>This commit changed %1 files at once:
%2

Roll all of them back to the state before the change?
The rollback itself is recorded in the history, so you can roll back again.</source>
        <translation>Esta confirmación modificó %1 archivos a la vez:
%2

¿Revertir todos al estado anterior al cambio?
La reversión también se registra en el historial, así que puede volver a revertirla.</translation>
    </message>
    <message>
        <source>Roll back %1 to the state before the change made at %2?
The rollback itself is recorded in the history, so you can roll back again.</source>
        <translation>¿Volver %1 al estado anterior al cambio realizado en %2?
La reversión también se registra en el historial, por lo que puede volver atrás de nuevo.</translation>
    </message>
    <message>
        <source>Clear edit record</source>
        <translation>Borrar registro de cambios</translation>
    </message>
    <message>
        <source>Delete the edit record of &quot;%1&quot; at %2?
The record can no longer be used for rollback after deletion.</source>
        <translation>¿Eliminar el registro de cambios de &quot;%1&quot; en %2?
Tras eliminarlo, el registro ya no podrá usarse para revertir.</translation>
    </message>
    <message>
        <source>Delete all %1 edit records?
All snapshots will be removed and cannot be recovered.</source>
        <translation>¿Eliminar los %1 registros de cambios?
Todas las instantáneas se eliminarán y no podrán recuperarse.</translation>
    </message>
    <message>
        <source>Delete the file &quot;%1&quot; created by AI?
The file will be removed from disk, all of its edit records will be cleared, unsaved changes will be lost, and this cannot be undone.</source>
        <translation>¿Eliminar el archivo «%1» creado por la IA?
El archivo se eliminará del disco, se borrarán todos sus registros de edición, los cambios sin guardar se perderán y la acción no se puede deshacer.</translation>
    </message>
</context>
<context>
    <name>AiHttpSettingsDialog</name>
    <message>
        <source>AI Model Settings</source>
        <translation>Configuración de modelos de IA</translation>
    </message>
    <message>
        <source>Add</source>
        <translation>Añadir</translation>
    </message>
    <message>
        <source>Delete</source>
        <translation>Eliminar</translation>
    </message>
    <message>
        <source>Confirm before switching</source>
        <translation>Confirmar antes de cambiar</translation>
    </message>
    <message>
        <source>When the current session has already sent requests, ask before switching the AI backend or model; uncheck to stop asking.</source>
        <translation>Si la sesión ya envió solicitudes, preguntar antes de cambiar el backend o el modelo de IA; desmarque para dejar de preguntar.</translation>
    </message>
    <message>
        <source>Shown in the model drop-down of the AI panel</source>
        <translation>Se muestra en el desplegable de modelos del panel de IA</translation>
    </message>
    <message>
        <source>You can enter a base URL (for example https://…/v1) and /chat/completions is appended automatically, or a full /chat/completions URL.</source>
        <translation>Puede introducir la dirección base (por ejemplo https://…/v1) y la aplicación añadirá /chat/completions automáticamente, o la dirección completa de /chat/completions.</translation>
    </message>
    <message>
        <source>Name</source>
        <translation>Nombre</translation>
    </message>
    <message>
        <source>Preset</source>
        <translation>Preajuste</translation>
    </message>
    <message>
        <source>Request URL</source>
        <translation>URL de acceso</translation>
    </message>
    <message>
        <source>Reset</source>
        <translation>Restablecer</translation>
    </message>
    <message>
        <source>Clear the saved public key fingerprint; the next connection asks for confirmation again</source>
        <translation>Borre la huella de clave pública guardada; la próxima conexión volverá a pedir confirmación</translation>
    </message>
    <message>
        <source>Copy fingerprint</source>
        <translation>Copiar huella</translation>
    </message>
    <message>
        <source>Copy the full public key fingerprint so it can be compared with the value from your administrator</source>
        <translation>Copie la huella de clave pública completa para compararla con el valor que proporcione el administrador</translation>
    </message>
    <message>
        <source>Handle certificate change…</source>
        <translation>Gestionar el cambio de certificado…</translation>
    </message>
    <message>
        <source>Show the differences between this certificate and the saved one, and decide by risk level whether to update the fingerprint</source>
        <translation>Muestra las diferencias entre este certificado y el guardado, y decida según el nivel de riesgo si actualizar la huella</translation>
    </message>
    <message>
        <source>Copied</source>
        <translation>Copiado</translation>
    </message>
    <message>
        <source>API key</source>
        <translation>Clave de API</translation>
    </message>
    <message>
        <source>Model</source>
        <translation>Modelo</translation>
    </message>
    <message>
        <source>Available models</source>
        <translation>Modelos disponibles</translation>
    </message>
    <message>
        <source> tokens</source>
        <translation> tokens</translation>
    </message>
    <message>
        <source>Context window of the current model. Before each request it is used to estimate the total size of system + history + tool results; when over budget, old tool results are stubbed first, then the oldest round is dropped.</source>
        <translation>Ventana de contexto del modelo actual. Antes de cada solicitud se usa para estimar el tamaño total de system + historial + resultados de herramientas; si se supera el presupuesto, primero se sustituyen los resultados antiguos por marcadores y luego se descarta la ronda más antigua.</translation>
    </message>
    <message>
        <source>Context window</source>
        <translation>Ventana de contexto</translation>
    </message>
    <message>
        <source> rounds</source>
        <translation> rondas</translation>
    </message>
    <message>
        <source>Hard limit on model round trips per answer. At about 5/8 the model is first asked to converge and conclude; at the hard limit tools are disabled and the answer is force-closed instead of failing outright.</source>
        <translation>Límite máximo de rondas del modelo por respuesta. Al llegar a unos 5/8 se pide al modelo que converja y concluya; al alcanzar el límite máximo se desactivan las herramientas y se fuerza el cierre en lugar de fallar directamente.</translation>
    </message>
    <message>
        <source>Tool round limit</source>
        <translation>Límite de rondas de herramientas</translation>
    </message>
    <message>
        <source>Unlimited</source>
        <translation>Sin límite</translation>
    </message>
    <message>
        <source>Upper limit on cumulative input tokens per answer. When reached, a dialog asks whether to extend the budget; 0 means unlimited. With roughly 65k tokens per round, 400k covers about 6 rounds.</source>
        <translation>Límite máximo de tokens de entrada acumulados por respuesta. Al alcanzarlo, un diálogo pregunta si se amplía el presupuesto; 0 significa sin límite. Con unos 65k tokens por ronda, 400k cubre unas 6 rondas.</translation>
    </message>
    <message>
        <source>Input token budget</source>
        <translation>Presupuesto de tokens de entrada</translation>
    </message>
    <message>
        <source> CNY per million tokens</source>
        <translation> CNY por millón de tokens</translation>
    </message>
    <message>
        <source>Price per input (prompt) token. Leave 0 to skip cost estimation, in which case the usage hint only shows token counts.</source>
        <translation>Precio por token de entrada (prompt). Deje 0 para no estimar el coste; en ese caso el aviso de uso solo muestra el número de tokens.</translation>
    </message>
    <message>
        <source>Input price</source>
        <translation>Precio de entrada</translation>
    </message>
    <message>
        <source>Price per output (completion) token. Leave 0 to skip cost estimation.</source>
        <translation>Precio por token de salida (completion). Deje 0 para no estimar el coste.</translation>
    </message>
    <message>
        <source>Output price</source>
        <translation>Precio de salida</translation>
    </message>
    <message>
        <source> s</source>
        <translation> s</translation>
    </message>
    <message>
        <source>Automatic retries on network failures, HTTP 429 or 5xx (0 = no retry)</source>
        <translation>Reintentos automáticos ante fallos de red, HTTP 429 o 5xx (0 = sin reintento)</translation>
    </message>
    <message>
        <source>Optional: role description attached to every conversation</source>
        <translation>Opcional: descripción del rol añadida a cada conversación</translation>
    </message>
    <message>
        <source>Absolute cap for a single request; it is stopped unconditionally when reached</source>
        <translation>Límite absoluto de una solicitud; se detiene al alcanzarlo</translation>
    </message>
    <message>
        <source>Timeout</source>
        <translation>Tiempo de espera</translation>
    </message>
    <message>
        <source>Max retries</source>
        <translation>Reintentos máximos</translation>
    </message>
    <message>
        <source>System prompt</source>
        <translation>Indicación del sistema</translation>
    </message>
    <message>
        <source>Stream output (show as it is generated)</source>
        <translation>Salida en streaming (mostrar mientras se genera)</translation>
    </message>
    <message>
        <source>Allow AI to edit files (must provide an edit code block in the reply)</source>
        <translation>Permitir que la IA modifique archivos (debe incluir un bloque de código edit en la respuesta)</translation>
    </message>
    <message>
        <source>Automatic syntax check after edits (C/C++; diagnostics fed back in the same round on failure)</source>
        <translation>Comprobación de sintaxis automática tras editar (C/C++; los diagnósticos se devuelven en la misma ronda si falla)</translation>
    </message>
    <message>
        <source>After apply_patch / create_file stages a C/C++ file, run a compiler syntax check immediately; on failure, return file:line and diagnostics directly to the model instead of running a full build.</source>
        <translation>Tras preparar un archivo C/C++ con apply_patch / create_file, ejecutar de inmediato una comprobación de sintaxis con el compilador; si falla, devolver file:line y los diagnósticos directamente al modelo sin ejecutar una compilación completa.</translation>
    </message>
    <message>
        <source>Allow the AI to use project tools (files and code index)</source>
        <translation>Permitir que la IA use herramientas del proyecto (archivos e índice de código)</translation>
    </message>
    <message>
        <source>The model can look up symbols, definitions, references, and call relationships, and can read files or list directories. Tools run locally and their results are sent back to the model, so an answer may involve several round trips. The model must support Function Calling.</source>
        <translation>El modelo puede consultar símbolos, definiciones, referencias y relaciones de llamada, además de leer archivos o listar directorios. Las herramientas se ejecutan localmente y sus resultados se devuelven al modelo, por lo que una respuesta puede requerir varias rondas. El modelo debe admitir Function Calling.</translation>
    </message>
    <message>
        <source>Allow the AI to run local commands (allow list, confirm in a dialog first)</source>
        <translation>Permitir que la IA ejecute comandos locales (lista de permitidos, con confirmación previa en un diálogo)</translation>
    </message>
    <message>
        <source>The model may request commands from the allow list such as adb, gradle or git. Commands do not go through a shell, and before each run the full command and working directory are shown so you decide whether to run it. The project tools above must also be enabled.</source>
        <translation>El modelo puede solicitar comandos de la lista de permitidos, como adb, gradle o git. Los comandos no pasan por el shell y, antes de cada ejecución, se muestran el comando completo y el directorio de trabajo para que usted decida si ejecutarlo. Las herramientas del proyecto de arriba también deben estar activadas.</translation>
    </message>
    <message>
        <source>TLS public key fingerprint</source>
        <translation>Huella de clave pública TLS</translation>
    </message>
    <message>
        <source>Note: each model stores its own endpoint, key and model name, and you can switch between them from the &quot;Model&quot; drop-down in the AI assistant panel. Keys are stored in plain text in the local configuration file, so do not enter them on a shared machine. On the first connection a dialog shows the certificate issuer and the full public key fingerprint; the request is sent and the fingerprint recorded only after you confirm. The fingerprint is used to detect later changes, so ordinary users do not need to judge whether the string itself is &quot;safe&quot;. When the fingerprint changes the request is aborted; you can review the old and new values on this page and update it only after accepting the risk. Tencent Cloud keys starting with sk-tp- belong to Token Plan: the endpoint must end with /plan/v3, and only models in the plan (such as hy3) are accessible.</source>
        <translation>Nota: cada modelo guarda su propia dirección de servicio, clave y nombre, y puede cambiar entre ellos desde el desplegable «Modelo» del panel del asistente de IA. Las claves se guardan en texto plano en el archivo de configuración local, así que no las introduzca en un equipo compartido. En la primera conexión, un diálogo muestra el emisor del certificado y la huella de clave pública completa; la solicitud se envía y la huella se registra solo tras su confirmación. La huella sirve para detectar cambios posteriores, así que el usuario normal no necesita juzgar por sí mismo si esa cadena es «segura». Cuando la huella cambia, la solicitud se aborta; en esta página puede revisar los valores antiguos y nuevos y actualizarla solo después de aceptar el riesgo. Las claves de Tencent Cloud que empiezan por sk-tp- pertenecen a Token Plan: la dirección debe terminar en /plan/v3 y solo son accesibles los modelos del plan (como hy3).</translation>
    </message>
    <message>
        <source>Test</source>
        <translation>Probar</translation>
    </message>
    <message>
        <source>Clicking &quot;Test&quot; sends a ping request with the current model and shows the raw output here</source>
        <translation>Al pulsar «Probar» se envía una solicitud ping con el modelo actual y la salida sin procesar aparece aquí</translation>
    </message>
    <message>
        <source>OK</source>
        <translation>Aceptar</translation>
    </message>
    <message>
        <source>Cancel</source>
        <translation>Cancelar</translation>
    </message>
    <message>
        <source>Choose a preset…</source>
        <translation>Elegir un preajuste…</translation>
    </message>
    <message>
        <source>Tencent Cloud TokenHub</source>
        <translation>Tencent Cloud TokenHub</translation>
    </message>
    <message>
        <source>Tencent Cloud Token Plan (Hunyuan)</source>
        <translation>Tencent Cloud Token Plan (Hunyuan)</translation>
    </message>
    <message>
        <source>Tencent Cloud LKEAP</source>
        <translation>Tencent Cloud LKEAP</translation>
    </message>
    <message>
        <source>DeepSeek (official)</source>
        <translation>DeepSeek (oficial)</translation>
    </message>
    <message>
        <source>OpenAI (official)</source>
        <translation>OpenAI (oficial)</translation>
    </message>
    <message>
        <source>Local Ollama</source>
        <translation>Ollama local</translation>
    </message>
    <message>
        <source>New model</source>
        <translation>Modelo nuevo</translation>
    </message>
    <message>
        <source>Cannot delete</source>
        <translation>No se puede eliminar</translation>
    </message>
    <message>
        <source>Keep at least one model.</source>
        <translation>Debe conservar al menos un modelo.</translation>
    </message>
    <message>
        <source>Unnamed model</source>
        <translation>Modelo sin nombre</translation>
    </message>
    <message>
        <source>Context window (%1)</source>
        <translation>Ventana de contexto (%1)</translation>
    </message>
    <message>
        <source>Incomplete model configuration</source>
        <translation>Configuración del modelo incompleta</translation>
    </message>
    <message>
        <source>Fill in at least the endpoint and the model name.</source>
        <translation>Rellene al menos la dirección del servicio y el nombre del modelo.</translation>
    </message>
    <message>
        <source>Insecure endpoint</source>
        <translation>Dirección de servicio no segura</translation>
    </message>
    <message>
        <source>Not pinned: on the first connection a dialog shows the certificate issuer and the full fingerprint; the request is recorded and sent only after you confirm.</source>
        <translation>Sin fijar: en la primera conexión, un diálogo muestra el emisor del certificado y la huella completa; la solicitud se registra y se envía solo tras su confirmación.</translation>
    </message>
    <message>
        <source>Pinned %1
%2 (SHA-256, full fingerprint)</source>
        <translation>Fijado %1
%2 (SHA-256, huella completa)</translation>
    </message>
    <message>
        <source>
Plus %1 backup fingerprints (the connection still works when the server renews its certificate or a CDN node switches)</source>
        <translation>
Además, %1 huellas de respaldo (la conexión sigue funcionando si el servidor renueva el certificado o cambia un nodo CDN)</translation>
    </message>
    <message>
        <source>
Issuer: %1</source>
        <translation>
Emisor: %1</translation>
    </message>
    <message>
        <source>
Valid: %1</source>
        <translation>
Validez: %1</translation>
    </message>
    <message>
        <source>
A certificate change was detected on this connection; click &quot;Handle certificate change…&quot; to review the differences.</source>
        <translation>
Se detectó un cambio de certificado en esta conexión; pulse «Gestionar el cambio de certificado…» para ver las diferencias.</translation>
    </message>
    <message>
        <source>A certificate fingerprint change was detected: click &quot;Handle certificate change…&quot; above to compare the old and new values.</source>
        <translation>Se detectó un cambio en la huella del certificado: pulse «Gestionar el cambio de certificado…» arriba para comparar los valores antiguos y nuevos.</translation>
    </message>
    <message>
        <source>The certificate fingerprint was updated; retrying the aborted connection.</source>
        <translation>Se actualizó la huella del certificado; reintentando la conexión abortada.</translation>
    </message>
    <message>
        <source>Reset certificate fingerprint</source>
        <translation>Restablecer la huella del certificado</translation>
    </message>
    <message>
        <source>Resetting forgets the saved fingerprint and the next connection asks for confirmation again.

Until then the application cannot detect a replaced certificate. Reset anyway?</source>
        <translation>Al restablecer se olvida la huella guardada y la próxima conexión volverá a pedir confirmación.

Hasta entonces, la aplicación no puede detectar si el certificado ha sido sustituido. ¿Restablecer de todos modos?</translation>
    </message>
    <message>
        <source>Certificate pinning cleared: the next connection asks for confirmation of the certificate fingerprint again.</source>
        <translation>Fijación de certificados borrada: la próxima conexión volverá a pedir confirmación de la huella del certificado.</translation>
    </message>
    <message>
        <source>(not probed yet)</source>
        <translation>(sin explorar)</translation>
    </message>
    <message>
        <source>Probing available models on %1…</source>
        <translation>Explorando los modelos disponibles en %1…</translation>
    </message>
    <message>
        <source>Probe failed: %1</source>
        <translation>Error de exploración: %1</translation>
    </message>
    <message>
        <source>TLS certificate fingerprint changed</source>
        <translation>La huella del certificado TLS ha cambiado</translation>
    </message>
    <message>
        <source>The server certificate does not match the saved public key fingerprint, so the connection was aborted before the request body was sent.

This may be a normal renewal, a certificate change or a CDN node switch, but it may also mean an intermediate gateway is replacing the certificate. Once you trust the current network, click &quot;Test&quot; again and choose &quot;Review differences and decide…&quot; in the prompt to update the fingerprint.</source>
        <translation>El certificado del servidor no coincide con la huella de clave pública guardada, así que la conexión se abortó antes de enviar el cuerpo de la solicitud.

Puede ser una renovación normal, un cambio de certificado o un cambio de nodo CDN, pero también puede indicar que una puerta intermedia sustituye el certificado. Cuando confíe en la red actual, pulse de nuevo «Probar» y elija «Ver diferencias y decidir…» en el aviso para actualizar la huella.</translation>
    </message>
    <message>
        <source>No certificate recorded</source>
        <translation>Sin certificado registrado</translation>
    </message>
    <message>
        <source>The first certificate confirmation was canceled and the probe request was not sent.

If you are not sure the current network is safe, switch to a trusted network and retry.</source>
        <translation>Se canceló la primera confirmación del certificado y la solicitud de prueba no se envió.

Si no está seguro de que la red actual sea segura, cambie a una red de confianza y vuelva a intentarlo.</translation>
    </message>
    <message>
        <source>API key unavailable</source>
        <translation>API Key no disponible</translation>
    </message>
    <message>
        <source>Available models (%1): %2</source>
        <translation>Modelos disponibles (%1): %2</translation>
    </message>
    <message>
        <source>This endpoint does not expose a model list; verified that the current model &quot;%1&quot; works.</source>
        <translation>Este servicio no ofrece una lista de modelos; se verificó que el modelo actual «%1» funciona.</translation>
    </message>
    <message>
        <source>— Finished —</source>
        <translation>— Finalizado —</translation>
    </message>
    <message>
        <source>Failed: </source>
        <translation>Error de ejecución: </translation>
    </message>
    <message>
        <source>Test request sent to %1…</source>
        <translation>Solicitud de prueba enviada a %1…</translation>
    </message>
</context>
<context>
    <name>AiModelProbe</name>
    <message>
        <source>Canceled: the certificate fingerprint of the first connection was not trusted, so the probe request was not sent.</source>
        <translation>Cancelado: no se confió en la huella del certificado de la primera conexión, así que la solicitud de prueba no se envió.</translation>
    </message>
    <message>
        <source>The probe cannot be resumed after the certificate confirmation; please retry.</source>
        <translation>La prueba no se puede reanudar tras confirmar el certificado; vuelva a intentarlo.</translation>
    </message>
    <message>
        <source>Aborted: the certificate fingerprint was not updated, so the probe request was not sent.</source>
        <translation>Abortado: no se actualizó la huella del certificado, así que la solicitud de prueba no se envió.</translation>
    </message>
</context>
<context>
    <name>AiPanel</name>
    <message>
        <source>Command timed out</source>
        <translation>Se agotó el tiempo de espera del comando</translation>
    </message>
    <message>
        <source>Command exited with code %1</source>
        <translation>El comando terminó con el código %1</translation>
    </message>
    <message>
        <source>Unknown error</source>
        <translation>Error desconocido</translation>
    </message>
    <message>
        <source>Cache</source>
        <translation>Caché</translation>
    </message>
    <message>
        <source>%1 ms</source>
        <translation>%1 ms</translation>
    </message>
    <message>
        <source>%1 KB</source>
        <translation>%1 KB</translation>
    </message>
    <message>
        <source>%1 B</source>
        <translation>%1 B</translation>
    </message>
    <message>
        <source> · No tests found (0 suites)</source>
        <translation> · No se encontraron pruebas (0 conjuntos)</translation>
    </message>
    <message>
        <source> · Failed: %1</source>
        <translation> · Fallidas: %1</translation>
    </message>
    <message>
        <source>%1: %2</source>
        <translation>%1: %2</translation>
    </message>
    <message>
        <source>Tool</source>
        <translation>Herramienta</translation>
    </message>
    <message>
        <source>Path</source>
        <translation>Ruta</translation>
    </message>
    <message>
        <source>Arguments</source>
        <translation>Argumentos</translation>
    </message>
    <message>
        <source>Lines</source>
        <translation>Líneas</translation>
    </message>
    <message>
        <source>Yes</source>
        <translation>Sí</translation>
    </message>
    <message>
        <source>No</source>
        <translation>No</translation>
    </message>
    <message>
        <source>Elapsed</source>
        <translation>Duración</translation>
    </message>
    <message>
        <source>Result</source>
        <translation>Resultado</translation>
    </message>
    <message>
        <source>Exit code</source>
        <translation>Código de salida</translation>
    </message>
    <message>
        <source>Build directory</source>
        <translation>Directorio de compilación</translation>
    </message>
    <message>
        <source>Test</source>
        <translation>Pruebas</translation>
    </message>
    <message>
        <source>No tests found (0 suites)</source>
        <translation>No se encontraron pruebas (0 conjuntos)</translation>
    </message>
    <message>
        <source>Timeout</source>
        <translation>Tiempo agotado</translation>
    </message>
    <message>
        <source>Error</source>
        <translation>Error</translation>
    </message>
    <message>
        <source>Output</source>
        <translation>Salida</translation>
    </message>
    <message>
        <source>Tool %1: %2</source>
        <translation>Herramienta %1: %2</translation>
    </message>
    <message>
        <source>Roll back to before this request</source>
        <translation>Revertir a antes de esta solicitud</translation>
    </message>
    <message>
        <source>%1 s</source>
        <translation>%1 s</translation>
    </message>
    <message>
        <source>%1 min %2 s</source>
        <translation>%1 min %2 s</translation>
    </message>
    <message>
        <source>%1 h %2 min</source>
        <translation>%1 h %2 min</translation>
    </message>
    <message>
        <source>Search sessions (title or content)</source>
        <translation>Buscar sesiones (título o contenido)</translation>
    </message>
    <message>
        <source>Cumulative AI active time in this session</source>
        <translation>Tiempo activo de IA acumulado en esta sesión</translation>
    </message>
    <message>
        <source>New session</source>
        <translation>Nueva conversación</translation>
    </message>
    <message>
        <source>Rename</source>
        <translation>Renombrar</translation>
    </message>
    <message>
        <source>Delete</source>
        <translation>Eliminar</translation>
    </message>
    <message>
        <source>Thinking…</source>
        <translation>Pensando…</translation>
    </message>
    <message>
        <source>AI backend</source>
        <translation>Backend de IA</translation>
    </message>
    <message>
        <source>Model</source>
        <translation>Modelo</translation>
    </message>
    <message>
        <source>Choose a model for the current AI backend; you can also type a model name and press Enter to apply.</source>
        <translation>Elija un modelo para el backend de IA actual; también puede escribir un nombre de modelo y pulsar Intro para aplicarlo.</translation>
    </message>
    <message>
        <source>TRAE CLI model</source>
        <translation>Modelo de TRAE CLI</translation>
    </message>
    <message>
        <source>Default model</source>
        <translation>Modelo predeterminado</translation>
    </message>
    <message>
        <source>Choose a built-in TRAE CLI model; leave empty to use the CLI default model.</source>
        <translation>Elija un modelo integrado de TRAE CLI; déjelo vacío para usar el modelo predeterminado de la CLI.</translation>
    </message>
    <message>
        <source>Type your question; press Ctrl+Enter to send</source>
        <translation>Escriba su pregunta; pulse Ctrl+Enter para enviar</translation>
    </message>
    <message>
        <source>Include selected code</source>
        <translation>Incluir código seleccionado</translation>
    </message>
    <message>
        <source>Include current file</source>
        <translation>Incluir archivo actual</translation>
    </message>
    <message>
        <source>Show execution trace</source>
        <translation>Mostrar el rastro de ejecución</translation>
    </message>
    <message>
        <source>Show the name, arguments, duration and result size of each AI tool call in the conversation</source>
        <translation>Muestra en la conversación el nombre, los argumentos, la duración y el tamaño del resultado de cada llamada a herramienta de la IA</translation>
    </message>
    <message>
        <source>Read-only</source>
        <translation>Solo lectura</translation>
    </message>
    <message>
        <source>Workspace writable</source>
        <translation>Escritura en el espacio de trabajo</translation>
    </message>
    <message>
        <source>Full access</source>
        <translation>Acceso completo</translation>
    </message>
    <message>
        <source>Read-only: the AI cannot modify files. Workspace writable: it can read and modify the current project. Full access: it can also reach paths outside the project; use with caution.</source>
        <translation>Solo lectura: la IA no puede modificar archivos. Escritura en el espacio de trabajo: puede leer y modificar el proyecto actual. Acceso completo: también puede acceder a rutas fuera del proyecto; úselo con precaución.</translation>
    </message>
    <message>
        <source>Switch traecli permissions</source>
        <translation>Cambiar permisos de traecli</translation>
    </message>
    <message>
        <source>Full access lets the AI read and modify files outside the project. Continue?</source>
        <translation>El acceso completo permite que la IA lea y modifique archivos fuera del proyecto. ¿Desea continuar?</translation>
    </message>
    <message>
        <source>Confirm</source>
        <translation>Confirmar</translation>
    </message>
    <message>
        <source>Cancel</source>
        <translation>Cancelar</translation>
    </message>
    <message>
        <source>Send</source>
        <translation>Enviar</translation>
    </message>
    <message>
        <source>Stop</source>
        <translation>Detener</translation>
    </message>
    <message>
        <source>Clear</source>
        <translation>Limpiar</translation>
    </message>
    <message>
        <source>Export</source>
        <translation>Exportar</translation>
    </message>
    <message>
        <source>Export the current session as Markdown or plain text</source>
        <translation>Exporta la sesión actual como Markdown o texto plano</translation>
    </message>
    <message>
        <source>Edit history</source>
        <translation>Historial de cambios</translation>
    </message>
    <message>
        <source>Command allow list</source>
        <translation>Lista de comandos permitidos</translation>
    </message>
    <message>
        <source>Review and revoke allowed commands, and toggle &quot;Allow all commands&quot;</source>
        <translation>Revise y revoque los comandos permitidos, y active o desactive «Permitir todos los comandos»</translation>
    </message>
    <message>
        <source>Clear session</source>
        <translation>Limpiar conversación</translation>
    </message>
    <message>
        <source>Clear the content of the current session?</source>
        <translation>¿Borrar el contenido de la conversación actual?</translation>
    </message>
    <message>
        <source>Delete session</source>
        <translation>Eliminar conversación</translation>
    </message>
    <message>
        <source>Delete the current session?</source>
        <translation>¿Eliminar la conversación actual?</translation>
    </message>
    <message>
        <source>AI Model Settings</source>
        <translation>Configuración de modelos de IA</translation>
    </message>
    <message>
        <source>TRAE CLI Settings</source>
        <translation>Configuración de TRAE CLI</translation>
    </message>
    <message>
        <source>Manage API models, endpoint, and API key</source>
        <translation>Gestionar modelos de API, endpoint y clave de API</translation>
    </message>
    <message>
        <source>Configure the TRAE CLI command, timeout, login method, and built-in models</source>
        <translation>Configurar el comando, tiempo de espera, método de inicio de sesión y modelos integrados de TRAE CLI</translation>
    </message>
    <message>
        <source>TRAE CLI</source>
        <translation>TRAE CLI</translation>
    </message>
    <message>
        <source>Modify %1</source>
        <translation>Modificar %1</translation>
    </message>
    <message>
        <source>Create %1</source>
        <translation>Crear %1</translation>
    </message>
    <message>
        <source>Delete %1</source>
        <translation>Eliminar %1</translation>
    </message>
    <message>
        <source>Committed %1 files: %2</source>
        <translation>Se confirmaron %1 archivos: %2</translation>
    </message>
    <message>
        <source>Discard staged changes</source>
        <translation>Descartar los cambios preparados</translation>
    </message>
    <message>
        <source>Discarded %1 staged files: %2</source>
        <translation>Se descartaron %1 archivos preparados: %2</translation>
    </message>
    <message>
        <source>Running command: %1</source>
        <translation>Ejecutando comando: %1</translation>
    </message>
    <message>
        <source>Build passed</source>
        <translation>Compilación correcta</translation>
    </message>
    <message>
        <source>No tests found (0 suites, %1)</source>
        <translation>No se encontraron pruebas (0 conjuntos, %1)</translation>
    </message>
    <message>
        <source>Tests passed</source>
        <translation>Pruebas superadas</translation>
    </message>
    <message>
        <source>[Show %1 earlier messages (%2 earlier messages in total)](session:older)</source>
        <translation>[Mostrar %1 mensajes anteriores (%2 mensajes anteriores en total)](session:older)</translation>
    </message>
    <message>
        <source>Rename session</source>
        <translation>Renombrar sesión</translation>
    </message>
    <message>
        <source>Session name (leave empty to derive it from the first question)</source>
        <translation>Nombre de la sesión (si lo deja vacío, se genera a partir de la primera pregunta)</translation>
    </message>
    <message>
        <source>Markdown (*.md)</source>
        <translation>Markdown (*.md)</translation>
    </message>
    <message>
        <source>Export session</source>
        <translation>Exportar sesión</translation>
    </message>
    <message>
        <source>Markdown (*.md);;Plain text (*.txt);;Trace JSON (*.json)</source>
        <translation>Markdown (*.md);;Texto sin formato (*.txt);;JSON de traza (*.json)</translation>
    </message>
    <message>
        <source>Export failed</source>
        <translation>Error al exportar</translation>
    </message>
    <message>
        <source>Cannot write file: %1</source>
        <translation>No se puede escribir el archivo: %1</translation>
    </message>
    <message>
        <source>Exported session trace: %1</source>
        <translation>Traza de sesión exportada: %1</translation>
    </message>
    <message>
        <source>%1
Exported at: %2

</source>
        <translation>%1
Exportado el: %2

</translation>
    </message>
    <message>
        <source>Exported at: %1</source>
        <translation>Exportado el: %1</translation>
    </message>
    <message>
        <source>[Tool] %1: %2

</source>
        <translation>[Herramienta] %1: %2

</translation>
    </message>
    <message>
        <source>[Note] %1

</source>
        <translation>[Aviso] %1

</translation>
    </message>
    <message>
        <source>User</source>
        <translation>Usuario</translation>
    </message>
    <message>
        <source>AI</source>
        <translation>IA</translation>
    </message>
    <message>
        <source>Actions performed:
%1

</source>
        <translation>Acciones realizadas:
%1

</translation>
    </message>
    <message>
        <source>**Actions performed**

%1

</source>
        <translation>**Acciones realizadas**

%1

</translation>
    </message>
    <message>
        <source>Exported the current session: %1</source>
        <translation>Se exportó la sesión actual: %1</translation>
    </message>
    <message>
        <source>Running for %1 · %2</source>
        <translation>En ejecución %1 · %2</translation>
    </message>
    <message>
        <source>Running for %1
%2</source>
        <translation>En ejecución %1
%2</translation>
    </message>
    <message>
        <source>Total session time %1</source>
        <translation>Duración total de la sesión %1</translation>
    </message>
    <message>
        <source>Session total: tokens %1 (input %2 / output %3)</source>
        <translation>Total de la sesión: tokens %1 (entrada %2 / salida %3)</translation>
    </message>
    <message>
        <source> · Estimated cost ¥%1</source>
        <translation> · Coste estimado ¥%1</translation>
    </message>
    <message>
        <source> · Estimated cost ¥%1 (no price configured for some requests)</source>
        <translation> · Coste estimado ¥%1 (algunas solicitudes no tienen precio configurado)</translation>
    </message>
    <message>
        <source> · No price configured; cost not estimated</source>
        <translation> · Sin precio configurado; no se estimó el coste</translation>
    </message>
    <message>
        <source> · Cache hits %1 (%2%)</source>
        <translation> · Aciertos de caché %1 (%2 %)</translation>
    </message>
    <message>
        <source>Running in background</source>
        <translation>Ejecutándose en segundo plano</translation>
    </message>
    <message>
        <source>Status</source>
        <translation>Estado</translation>
    </message>
    <message>
        <source>Background task</source>
        <translation>Tarea en segundo plano</translation>
    </message>
    <message>
        <source>tokens %1</source>
        <translation>tokens %1</translation>
    </message>
</context>
<context>
    <name>AiSettingsDialog</name>
    <message>
        <source>TRAE CLI Settings</source>
        <translation>Configuración de TRAE CLI</translation>
    </message>
    <message>
        <source>TRAE CLI</source>
        <translation>TRAE CLI</translation>
    </message>
    <message>
        <source>Custom external command</source>
        <translation>Comando externo personalizado</translation>
    </message>
    <message>
        <source>Loopback self-test (offline)</source>
        <translation>Autoprueba de bucle (sin conexión)</translation>
    </message>
    <message>
        <source>Leave empty to use the TRAE CLI default model</source>
        <translation>Déjelo vacío para usar el modelo predeterminado de TRAE CLI</translation>
    </message>
    <message>
        <source>Suggestions come from `traecli models`; you can also type a model name directly.</source>
        <translation>Las sugerencias provienen de `traecli models`; también puede escribir un nombre de modelo.</translation>
    </message>
    <message>
        <source>Preset</source>
        <translation>Preajuste</translation>
    </message>
    <message>
        <source>Model</source>
        <translation>Modelo</translation>
    </message>
    <message>
        <source>Status</source>
        <translation>Estado</translation>
    </message>
    <message>
        <source>Advanced settings</source>
        <translation>Configuración avanzada</translation>
    </message>
    <message>
        <source>e.g. traecli exec --color never -</source>
        <translation>p. ej. traecli exec --color never -</translation>
    </message>
    <message>
        <source>Leave empty to use the current project root</source>
        <translation>Déjelo vacío para usar la raíz del proyecto actual</translation>
    </message>
    <message>
        <source> s</source>
        <translation> s</translation>
    </message>
    <message>
        <source>Cumulative time limit excluding tool execution; the timer pauses while tools run, so long scripts can be followed to completion</source>
        <translation>Límite de tiempo acumulado excluyendo la ejecución de herramientas; el temporizador se pausa mientras se ejecutan, por lo que los scripts largos pueden seguirse hasta el final</translation>
    </message>
    <message>
        <source>If no output arrives within this period, the request is treated as stuck and stopped</source>
        <translation>Si no llega ninguna salida en este periodo, se considera bloqueada y se detiene</translation>
    </message>
    <message>
        <source>Local encoding</source>
        <translation>Codificación local</translation>
    </message>
    <message>
        <source>JSONL protocol</source>
        <translation>Protocolo JSONL</translation>
    </message>
    <message>
        <source>Plain-text prompt</source>
        <translation>Indicación en texto sin formato</translation>
    </message>
    <message>
        <source>traecli event stream</source>
        <translation>flujo de eventos de traecli</translation>
    </message>
    <message>
        <source>One per line, e.g. KEY=VALUE</source>
        <translation>Uno por línea, p. ej. KEY=VALUE</translation>
    </message>
    <message>
        <source>Browse…</source>
        <translation>Examinar…</translation>
    </message>
    <message>
        <source>Command</source>
        <translation>Comando</translation>
    </message>
    <message>
        <source>Working directory</source>
        <translation>Directorio de trabajo</translation>
    </message>
    <message>
        <source>Request mode</source>
        <translation>Modo de solicitud</translation>
    </message>
    <message>
        <source>Timeout</source>
        <translation>Tiempo de espera</translation>
    </message>
    <message>
        <source>Idle timeout</source>
        <translation>Tiempo de espera por inactividad</translation>
    </message>
    <message>
        <source>Output encoding</source>
        <translation>Codificación de salida</translation>
    </message>
    <message>
        <source>Environment variables</source>
        <translation>Variables de entorno</translation>
    </message>
    <message>
        <source>Test</source>
        <translation>Probar</translation>
    </message>
    <message>
        <source>Sign in</source>
        <translation>Iniciar sesión</translation>
    </message>
    <message>
        <source>Sign out</source>
        <translation>Cerrar sesión</translation>
    </message>
    <message>
        <source>Click Test to send a ping request; the raw output is shown here</source>
        <translation>Haga clic en Probar para enviar una solicitud ping; aquí se muestra la salida sin procesar</translation>
    </message>
    <message>
        <source>OK</source>
        <translation>Aceptar</translation>
    </message>
    <message>
        <source>Cancel</source>
        <translation>Cancelar</translation>
    </message>
    <message>
        <source>A sign-in terminal has been opened; this window re-checks automatically when you come back.</source>
        <translation>Se ha abierto una terminal de inicio de sesión; esta ventana volverá a comprobarlo automáticamente al regresar.</translation>
    </message>
    <message>
        <source>The current command is not traecli; sign-in status is not checked.</source>
        <translation>El comando actual no es traecli; no se comprueba el estado de sesión.</translation>
    </message>
    <message>
        <source>traecli was not found. Install it first, or expand &quot;Advanced settings&quot; to specify the executable path.</source>
        <translation>No se encontró traecli. Instálelo primero o despliegue «Configuración avanzada» para indicar la ruta del ejecutable.</translation>
    </message>
    <message>
        <source>traecli detected: %1</source>
        <translation>traecli detectado: %1</translation>
    </message>
    <message>
        <source>Current account: %1 (%2)</source>
        <translation>Cuenta actual: %1 (%2)</translation>
    </message>
    <message>
        <source>Current account: %1</source>
        <translation>Cuenta actual: %1</translation>
    </message>
    <message>
        <source>Current account: not signed in</source>
        <translation>Cuenta actual: sin iniciar sesión</translation>
    </message>
    <message>
        <source>Sign out of the current TRAE CLI account?</source>
        <translation>¿Cerrar la sesión de la cuenta actual de TRAE CLI?</translation>
    </message>
    <message>
        <source>Confirm</source>
        <translation>Confirmar</translation>
    </message>
    <message>
        <source>Sign-in status: signing out…</source>
        <translation>Estado de sesión: cerrando sesión…</translation>
    </message>
    <message>
        <source>Sign-in status: checking…</source>
        <translation>Estado de sesión: comprobando…</translation>
    </message>
    <message>
        <source>Sign-in status: unknown (the command did not respond)</source>
        <translation>Estado de sesión: desconocido (el comando no responde)</translation>
    </message>
    <message>
        <source>Sign-in status: signed in</source>
        <translation>Estado de sesión: sesión iniciada</translation>
    </message>
    <message>
        <source>Sign-in status: not signed in; click &quot;Sign in&quot;</source>
        <translation>Estado de sesión: sin iniciar; pulse «Iniciar sesión»</translation>
    </message>
    <message>
        <source>Sign-in status: unknown</source>
        <translation>Estado de sesión: desconocido</translation>
    </message>
    <message>
        <source>Select the traecli executable</source>
        <translation>Seleccione el ejecutable de traecli</translation>
    </message>
    <message>
        <source>Note: run traecli login first. The command uses --json to emit an event stream, and only the final answer is shown; reasoning and tool calls are hidden. At the bottom of the AI panel you can switch traecli permissions: read-only / workspace writable (default; the AI can read and modify the current project) / full access (it can also reach paths outside the project). If you only want the AI to see the current file, tick &quot;Include current file&quot; to put the content into the prompt.</source>
        <translation>Nota: ejecute primero traecli login. El comando usa --json para emitir un flujo de eventos y solo se muestra la respuesta final; el razonamiento y las llamadas a herramientas se ocultan. En la parte inferior del panel de IA puede cambiar los permisos de traecli: solo lectura / escritura en el espacio de trabajo (predeterminado; la IA puede leer y modificar el proyecto actual) / acceso completo (también puede acceder a rutas fuera del proyecto). Si solo quiere que la IA vea el archivo actual, marque «Incluir archivo actual» para incluir el contenido en el mensaje.</translation>
    </message>
    <message>
        <source>Note: the loopback self-test is offline and only echoes one protocol message, just to confirm the channel works.</source>
        <translation>Nota: la autoprueba de bucle es sin conexión y solo devuelve un mensaje de protocolo, para confirmar que el canal funciona.</translation>
    </message>
    <message>
        <source>Note: the JSONL protocol writes the request to the command&apos;s stdin as one line of JSON (then closes it) and reads stdout line by line, showing non-JSON lines as plain text; plain-text mode writes only the question itself.</source>
        <translation>Nota: el protocolo JSONL escribe la solicitud en la entrada estándar del comando como una línea de JSON (y luego la cierra) y lee la salida estándar línea por línea, mostrando como texto sin formato las líneas que no son JSON; el modo de texto sin formato escribe solo la pregunta.</translation>
    </message>
    <message>
        <source>— Finished —</source>
        <translation>— Finalizado —</translation>
    </message>
    <message>
        <source>Failed: </source>
        <translation>Error: </translation>
    </message>
    <message>
        <source>Test request sent…</source>
        <translation>Solicitud de prueba enviada…</translation>
    </message>
</context>
<context>
    <name>ClangIndex</name>
    <message>
        <source>libclang major version %1 is lower than the required %2; the symbol index may be incomplete</source>
        <translation>La versión principal de libclang %1 es inferior a la requerida %2; el índice de símbolos puede quedar incompleto</translation>
    </message>
    <message>
        <source>libclang index is not initialized</source>
        <translation>El índice de libclang no está inicializado</translation>
    </message>
    <message>
        <source>Parse failed: </source>
        <translation>Error de análisis: </translation>
    </message>
</context>
<context>
    <name>CodeEditor</name>
    <message>
        <source>Cannot open file: </source>
        <translation>No se puede abrir el archivo: </translation>
    </message>
    <message>
        <source>File has no associated path</source>
        <translation>El archivo no tiene una ruta asociada</translation>
    </message>
    <message>
        <source>The file was modified by another program; saving was blocked: </source>
        <translation>El archivo fue modificado por otro programa; se bloqueó el guardado: </translation>
    </message>
    <message>
        <source>Cannot write file: </source>
        <translation>No se puede escribir el archivo: </translation>
    </message>
    <message>
        <source>Error</source>
        <translation>Error</translation>
    </message>
    <message>
        <source>Warning</source>
        <translation>Advertencia</translation>
    </message>
    <message>
        <source>Information</source>
        <translation>Información</translation>
    </message>
    <message>
        <source>Go to Definition</source>
        <translation>Ir a la definición</translation>
    </message>
    <message>
        <source>Go to Prototype</source>
        <translation>Ir al prototipo</translation>
    </message>
    <message>
        <source>Find Callers</source>
        <translation>Buscar llamadores</translation>
    </message>
    <message>
        <source>Rename symbol…</source>
        <translation>Cambiar nombre de símbolo…</translation>
    </message>
    <message>
        <source>Ask AI</source>
        <translation>Preguntar a la IA</translation>
    </message>
</context>
<context>
    <name>CommandAllowList</name>
    <message>
        <source>git subcommand is missing</source>
        <translation>falta el subcomando de git</translation>
    </message>
    <message>
        <source>Read-only version/help query</source>
        <translation>Consulta de versión/ayuda de solo lectura</translation>
    </message>
    <message>
        <source>Switches the repository or injects configuration; needs manual confirmation</source>
        <translation>Cambia de repositorio o inyecta configuración; requiere confirmación manual</translation>
    </message>
    <message>
        <source>Contains an unrecognized git global option</source>
        <translation>Contiene una opción global de git no reconocida</translation>
    </message>
    <message>
        <source>No git subcommand specified</source>
        <translation>No se especificó ningún subcomando de git</translation>
    </message>
    <message>
        <source>Contains options that may run external programs or read/write files outside the project</source>
        <translation>Contiene opciones que pueden ejecutar programas externos o leer/escribir archivos fuera del proyecto</translation>
    </message>
    <message>
        <source>Read-only query; writes no files and uses no network</source>
        <translation>Consulta de solo lectura; no escribe archivos ni usa la red</translation>
    </message>
    <message>
        <source>Deletes or rewrites branches</source>
        <translation>Elimina o reescribe ramas</translation>
    </message>
    <message>
        <source>Read-only branch query</source>
        <translation>Consulta de ramas de solo lectura</translation>
    </message>
    <message>
        <source>Creates a branch</source>
        <translation>Crea una rama</translation>
    </message>
    <message>
        <source>Deletes tags</source>
        <translation>Elimina etiquetas</translation>
    </message>
    <message>
        <source>Read-only tag query</source>
        <translation>Consulta de etiquetas de solo lectura</translation>
    </message>
    <message>
        <source>Creates a tag</source>
        <translation>Crea una etiqueta</translation>
    </message>
    <message>
        <source>Read-only remote configuration query</source>
        <translation>Consulta de la configuración remota de solo lectura</translation>
    </message>
    <message>
        <source>Contacts the remote repository</source>
        <translation>Accede al repositorio remoto</translation>
    </message>
    <message>
        <source>Modifies the remote configuration</source>
        <translation>Modifica la configuración remota</translation>
    </message>
    <message>
        <source>Modifies the local or global git configuration</source>
        <translation>Modifica la configuración de git local o global</translation>
    </message>
    <message>
        <source>Read-only git configuration query</source>
        <translation>Consulta de la configuración de git de solo lectura</translation>
    </message>
    <message>
        <source>Writes the repository configuration</source>
        <translation>Escribe la configuración del repositorio</translation>
    </message>
    <message>
        <source>Read-only stash query</source>
        <translation>Consulta del stash de solo lectura</translation>
    </message>
    <message>
        <source>Discards stash contents</source>
        <translation>Descarta el contenido del stash</translation>
    </message>
    <message>
        <source>Modifies the stash</source>
        <translation>Modifica el stash</translation>
    </message>
    <message>
        <source>Read-only reflog query</source>
        <translation>Consulta del reflog de solo lectura</translation>
    </message>
    <message>
        <source>Deletes reflog entries</source>
        <translation>Elimina entradas del reflog</translation>
    </message>
    <message>
        <source>Modifies the reflog</source>
        <translation>Modifica el reflog</translation>
    </message>
    <message>
        <source>Read-only worktree query</source>
        <translation>Consulta de árboles de trabajo de solo lectura</translation>
    </message>
    <message>
        <source>Creates a worktree</source>
        <translation>Crea un árbol de trabajo</translation>
    </message>
    <message>
        <source>Deletes or rewrites worktrees</source>
        <translation>Elimina o reescribe árboles de trabajo</translation>
    </message>
    <message>
        <source>Read-only submodule query</source>
        <translation>Consulta de submódulos de solo lectura</translation>
    </message>
    <message>
        <source>Runs commands or contacts remote submodules</source>
        <translation>Ejecuta comandos o accede a submódulos remotos</translation>
    </message>
    <message>
        <source>Removes the submodule working tree</source>
        <translation>Elimina el árbol de trabajo del submódulo</translation>
    </message>
    <message>
        <source>Modifies the submodule configuration</source>
        <translation>Modifica la configuración de los submódulos</translation>
    </message>
    <message>
        <source>Read-only git notes query</source>
        <translation>Consulta de notas de git de solo lectura</translation>
    </message>
    <message>
        <source>Modifies git notes</source>
        <translation>Modifica las notas de git</translation>
    </message>
    <message>
        <source>Uses the network, rewrites history or handles credentials</source>
        <translation>Usa la red, reescribe el historial o gestiona credenciales</translation>
    </message>
    <message>
        <source>Only previews what clean would remove; deletes nothing</source>
        <translation>Solo muestra una vista previa de la limpieza; no elimina archivos</translation>
    </message>
    <message>
        <source>Deletes untracked files</source>
        <translation>Elimina archivos no rastreados</translation>
    </message>
    <message>
        <source>Discards workspace changes</source>
        <translation>Descarta los cambios del espacio de trabajo</translation>
    </message>
    <message>
        <source>Moves branches or the index</source>
        <translation>Mueve ramas o el índice</translation>
    </message>
    <message>
        <source>May overwrite or discard workspace changes</source>
        <translation>Puede sobrescribir o descartar cambios del espacio de trabajo</translation>
    </message>
    <message>
        <source>Switches branches or restores files</source>
        <translation>Cambia de rama o restaura archivos</translation>
    </message>
    <message>
        <source>Overwrites workspace files</source>
        <translation>Sobrescribe archivos del espacio de trabajo</translation>
    </message>
    <message>
        <source>Switches branches</source>
        <translation>Cambia de rama</translation>
    </message>
    <message>
        <source>Modifies the index</source>
        <translation>Modifica el índice</translation>
    </message>
    <message>
        <source>Deletes workspace files</source>
        <translation>Elimina archivos del espacio de trabajo</translation>
    </message>
    <message>
        <source>Modifies the repository or workspace</source>
        <translation>Modifica el repositorio o el espacio de trabajo</translation>
    </message>
    <message>
        <source>Contacts the remote and updates local refs</source>
        <translation>Accede al remoto y actualiza las referencias locales</translation>
    </message>
    <message>
        <source>Unrecognized git subcommand, treated as high risk</source>
        <translation>Subcomando de git no reconocido, tratado como riesgo alto</translation>
    </message>
    <message>
        <source>An interactive interpreter may stay open for a long time</source>
        <translation>Un intérprete interactivo puede permanecer abierto mucho tiempo</translation>
    </message>
    <message>
        <source>Runs arbitrary Python code</source>
        <translation>Ejecuta código Python arbitrario</translation>
    </message>
    <message>
        <source>Runs test code from the project</source>
        <translation>Ejecuta código de prueba del proyecto</translation>
    </message>
    <message>
        <source>Loads and runs an arbitrary Python module</source>
        <translation>Carga y ejecuta un módulo de Python arbitrario</translation>
    </message>
    <message>
        <source>Runs code from standard input</source>
        <translation>Ejecuta código desde la entrada estándar</translation>
    </message>
    <message>
        <source>Runs a script from the project</source>
        <translation>Ejecuta un script del proyecto</translation>
    </message>
    <message>
        <source>Cannot tell what Python will run</source>
        <translation>No se puede saber qué ejecutará Python</translation>
    </message>
    <message>
        <source>No adb subcommand specified</source>
        <translation>No se especificó ningún subcomando de adb</translation>
    </message>
    <message>
        <source>Read-only device status query</source>
        <translation>Consulta del estado del dispositivo de solo lectura</translation>
    </message>
    <message>
        <source>Reads the log once</source>
        <translation>Lee el registro una sola vez</translation>
    </message>
    <message>
        <source>Streams the log continuously and may not exit</source>
        <translation>Lee el registro de forma continua y puede no terminar</translation>
    </message>
    <message>
        <source>Modifies the device or runs commands on it</source>
        <translation>Modifica el dispositivo o ejecuta comandos en él</translation>
    </message>
    <message>
        <source>Operates on the device</source>
        <translation>Opera sobre el dispositivo</translation>
    </message>
    <message>
        <source>Runs scripts or installs files</source>
        <translation>Ejecuta scripts o instala archivos</translation>
    </message>
    <message>
        <source>Configures or builds the project</source>
        <translation>Configura o compila el proyecto</translation>
    </message>
    <message>
        <source>Deletes build artifacts</source>
        <translation>Elimina artefactos de compilación</translation>
    </message>
    <message>
        <source>Read-only build graph query</source>
        <translation>Consulta del grafo de compilación de solo lectura</translation>
    </message>
    <message>
        <source>Builds the project</source>
        <translation>Compila el proyecto</translation>
    </message>
    <message>
        <source>Writes to system directories</source>
        <translation>Escribe en directorios del sistema</translation>
    </message>
    <message>
        <source>Only lists test cases</source>
        <translation>Solo enumera los casos de prueba</translation>
    </message>
    <message>
        <source>Runs tests</source>
        <translation>Ejecuta las pruebas</translation>
    </message>
    <message>
        <source>Runs build tasks</source>
        <translation>Ejecuta tareas de compilación</translation>
    </message>
    <message>
        <source>Uses the network or modifies dependencies</source>
        <translation>Usa la red o modifica dependencias</translation>
    </message>
    <message>
        <source>Builds or tests the project</source>
        <translation>Compila o prueba el proyecto</translation>
    </message>
    <message>
        <source>Read-only version query</source>
        <translation>Consulta de versión de solo lectura</translation>
    </message>
    <message>
        <source>Runs code or accesses the network</source>
        <translation>Ejecuta código o accede a la red</translation>
    </message>
    <message>
        <source>Uses the network or runs install scripts</source>
        <translation>Usa la red o ejecuta scripts de instalación</translation>
    </message>
    <message>
        <source>Runs project scripts</source>
        <translation>Ejecuta scripts del proyecto</translation>
    </message>
    <message>
        <source>Runs project code</source>
        <translation>Ejecuta código del proyecto</translation>
    </message>
    <message>
        <source>Compiles and writes output files</source>
        <translation>Compila y escribe archivos de salida</translation>
    </message>
    <message>
        <source>Unrecognized program, treated as high risk</source>
        <translation>Programa no reconocido, tratado como riesgo alto</translation>
    </message>
    <message>
        <source>Deletes or overwrites files, destroys devices or changes system state</source>
        <translation>Elimina o sobrescribe archivos, destruye dispositivos o cambia el estado del sistema</translation>
    </message>
    <message>
        <source>Recursively changes permissions or ownership, possibly affecting files outside the project</source>
        <translation>Cambia permisos o propietario de forma recursiva, posiblemente afectando archivos fuera del proyecto</translation>
    </message>
    <message>
        <source>find deletes files or runs external programs</source>
        <translation>find elimina archivos o ejecuta programas externos</translation>
    </message>
    <message>
        <source>rsync --delete removes extra files at the destination</source>
        <translation>rsync --delete elimina archivos sobrantes en el destino</translation>
    </message>
    <message>
        <source>git rm deletes workspace files</source>
        <translation>git rm elimina archivos del espacio de trabajo</translation>
    </message>
    <message>
        <source>git reset --hard discards workspace changes</source>
        <translation>git reset --hard descarta los cambios del espacio de trabajo</translation>
    </message>
    <message>
        <source>git clean deletes untracked files</source>
        <translation>git clean elimina archivos no rastreados</translation>
    </message>
    <message>
        <source>Force push rewrites the remote history</source>
        <translation>El envío forzado reescribe el historial remoto</translation>
    </message>
    <message>
        <source>Deletes a branch</source>
        <translation>Elimina una rama</translation>
    </message>
    <message>
        <source>git checkout overwrites workspace files</source>
        <translation>git checkout sobrescribe archivos del espacio de trabajo</translation>
    </message>
    <message>
        <source>git restore overwrites workspace files</source>
        <translation>git restore sobrescribe archivos del espacio de trabajo</translation>
    </message>
    <message>
        <source>Discards stash entries</source>
        <translation>Descarta las entradas del stash</translation>
    </message>
</context>
<context>
    <name>CommandAllowListDialog</name>
    <message>
        <source>Command allow list</source>
        <translation>Lista de comandos permitidos</translation>
    </message>
    <message>
        <source>Commands that hit the allow list no longer show a dialog; the AI panel leaves a note instead. Most entries require the program name, all arguments and the working directory to match exactly; git read-only subcommands (status, log, diff, show, etc.) are allowed by &quot;subcommand + same project directory&quot;, so different arguments still match, but options such as --exec-path, --git-dir or --output still require confirmation command by command, as do write subcommands (commit, merge, push, etc.). Permanent entries expire after 30 days without use; programs that run scripts or build files from the project (make, gradlew, npm, etc.) are only allowed for the current run.</source>
        <translation>Los comandos que coinciden con la lista ya no muestran un diálogo; el panel de IA deja una nota en su lugar. La mayoría de las entradas exigen que el nombre del programa, todos los argumentos y el directorio de trabajo coincidan exactamente; los subcomandos git de solo lectura (status, log, diff, show, etc.) se permiten por «subcomando + mismo directorio de proyecto», así que otros argumentos también coinciden, pero las opciones como --exec-path, --git-dir o --output siguen exigiendo confirmación comando a comando, igual que los subcomandos de escritura (commit, merge, push, etc.). Las entradas permanentes caducan tras 30 días sin uso; los programas que ejecutan scripts o archivos de compilación del proyecto (make, gradlew, npm, etc.) solo se permiten durante la ejecución actual.</translation>
    </message>
    <message>
        <source>Allow all commands (only destructive ones such as rm, dd or git reset --hard still need confirmation)</source>
        <translation>Permitir todos los comandos (solo los destructivos, como rm, dd o git reset --hard, siguen requiriendo confirmación)</translation>
    </message>
    <message>
        <source>Applies globally and stays on when you switch projects. While enabled, the program allow list no longer applies and commands for building, testing or querying run directly; commands that delete or overwrite data, such as rm, dd, mkfs, truncate or git reset --hard, still show a dialog every time.</source>
        <translation>Se aplica globalmente y se mantiene al cambiar de proyecto. Mientras está activo, la lista de programas permitidos deja de aplicarse y los comandos de compilación, prueba o consulta se ejecutan directamente; los comandos que borran o sobrescriben datos, como rm, dd, mkfs, truncate o git reset --hard, siguen mostrando un diálogo cada vez.</translation>
    </message>
    <message>
        <source>Program</source>
        <translation>Programa</translation>
    </message>
    <message>
        <source>Arguments</source>
        <translation>Argumentos</translation>
    </message>
    <message>
        <source>Working directory</source>
        <translation>Directorio de trabajo</translation>
    </message>
    <message>
        <source>Scope / Usage</source>
        <translation>Ámbito / Uso</translation>
    </message>
    <message>
        <source>Close</source>
        <translation>Cerrar</translation>
    </message>
    <message>
        <source>Remove selected</source>
        <translation>Quitar seleccionados</translation>
    </message>
    <message>
        <source>Clear all</source>
        <translation>Borrar todo</translation>
    </message>
    <message>
        <source>%1 · %2 · used %3 times · %4</source>
        <translation>%1 · %2 · usado %3 veces · %4</translation>
    </message>
    <message>
        <source>(no allow records for the current project)</source>
        <translation>(no hay registros de permisos para el proyecto actual)</translation>
    </message>
</context>
<context>
    <name>CommandRunner</name>
    <message>
        <source>There are staged changes that have not been applied yet (%1). Call commit_edits first so the user can confirm applying them, then start the build again; otherwise the build or test still uses the old code on disk.</source>
        <translation>Hay cambios preparados que aún no se han aplicado (%1). Llame primero a commit_edits para que el usuario confirme su aplicación y vuelva a iniciar la compilación; de lo contrario, la compilación o las pruebas seguirán usando el código antiguo del disco.</translation>
    </message>
    <message>
        <source>All commands allowed (except destructive ones): %1</source>
        <translation>Todos los comandos permitidos (excepto los destructivos): %1</translation>
    </message>
    <message>
        <source>Allowed automatically by the command allow list: %1</source>
        <translation>Permitido automáticamente por la lista de comandos permitidos: %1</translation>
    </message>
    <message>
        <source>The model rated this a higher risk than the local assessment: %1</source>
        <translation>El modelo lo valoró como de mayor riesgo que la evaluación local: %1</translation>
    </message>
    <message>
        <source>Low-risk command allowed automatically (%1): %2</source>
        <translation>Comando de bajo riesgo permitido automáticamente (%1): %2</translation>
    </message>
    <message>
        <source>Allowed a python call already confirmed in this session: %1</source>
        <translation>Se permitió una llamada python ya confirmada en esta sesión: %1</translation>
    </message>
</context>
<context>
    <name>ExternalCommandProvider</name>
    <message>
        <source>…(truncated)</source>
        <translation>…(truncado)</translation>
    </message>
    <message>
        <source>The previous request is still running</source>
        <translation>La solicitud anterior aún está en curso</translation>
    </message>
    <message>
        <source>No external command configured; set one in AI Settings</source>
        <translation>No hay un comando externo configurado; configúrelo en Configuración de IA</translation>
    </message>
    <message>
        <source>The external command is empty</source>
        <translation>El comando externo está vacío</translation>
    </message>
    <message>
        <source>The previous traecli session expired; resending the conversation context this round</source>
        <translation>La sesión traecli anterior caducó; se reenvía el contexto de la conversación en esta ronda</translation>
    </message>
    <message>
        <source>Cannot start command: %1</source>
        <translation>No se puede iniciar el comando: %1</translation>
    </message>
    <message>
        <source>The external command reported an error</source>
        <translation>El comando externo informó un error</translation>
    </message>
    <message>
        <source>Still working…</source>
        <translation>Procesando…</translation>
    </message>
    <message>
        <source>Running command: %1</source>
        <translation>Ejecutando comando: %1</translation>
    </message>
    <message>
        <source>Running command…</source>
        <translation>Ejecutando comando…</translation>
    </message>
    <message>
        <source>Thinking…</source>
        <translation>Pensando…</translation>
    </message>
    <message>
        <source>Background task finished</source>
        <translation>La tarea en segundo plano ha finalizado</translation>
    </message>
    <message>
        <source>Background task status: %1</source>
        <translation>Estado de la tarea en segundo plano: %1</translation>
    </message>
    <message>
        <source>Failed to resume the traecli session; the expired session was cleared and the context will be resent next round</source>
        <translation>No se pudo reanudar la sesión traecli; se borró la sesión caducada y el contexto se reenviará en la siguiente ronda</translation>
    </message>
    <message>
        <source>The command terminated abnormally (exit code %1)</source>
        <translation>El comando terminó de forma anormal (código de salida %1)</translation>
    </message>
    <message>
        <source>The traecli session ended unexpectedly</source>
        <translation>La sesión traecli terminó de forma inesperada</translation>
    </message>
    <message>
        <source>traecli did not finish this turn; it may have failed during a tool call</source>
        <translation>traecli no completó este turno; puede haber fallado durante una llamada de herramienta</translation>
    </message>
    <message>
        <source>traecli returned no final answer (it may be unable to read files because the local sandbox is unavailable). Tick &quot;Attach current file&quot; and retry.</source>
        <translation>traecli no devolvió una respuesta final (puede que no pueda leer archivos porque el entorno aislado local no está disponible). Marque «Adjuntar archivo actual» y reintente.</translation>
    </message>
    <message>
        <source>Request hit a transient network/sign-in error; retrying once automatically in %1 seconds: %2</source>
        <translation>La solicitud encontró un error temporal de red/inicio de sesión; se reintentará automáticamente una vez en %1 segundos: %2</translation>
    </message>
    <message>
        <source>This round was interrupted by a timeout; resuming the traecli session automatically in %1 seconds (%2)</source>
        <translation>Esta ronda se interrumpió por tiempo agotado; la sesión traecli se reanudará automáticamente en %1 segundos (%2)</translation>
    </message>
    <message>
        <source>Execution timed out (over %1 seconds accumulated outside tool execution; last event: %2)</source>
        <translation>Tiempo de ejecución agotado (más de %1 segundos acumulados fuera de la ejecución de herramientas; último evento: %2)</translation>
    </message>
    <message>
        <source>None</source>
        <translation>Ninguno</translation>
    </message>
    <message>
        <source>; already auto-resumed once, not resuming again</source>
        <translation>; ya se reanudó automáticamente una vez; no se reanudará de nuevo</translation>
    </message>
    <message>
        <source>Execution timed out (no output for over %1 seconds; last event: %2; unfinished tools: %3; %4 seconds elapsed this round)</source>
        <translation>Tiempo de ejecución agotado (sin salida durante más de %1 segundos; último evento: %2; herramientas sin terminar: %3; %4 segundos transcurridos en esta ronda)</translation>
    </message>
    <message>
        <source>Session established</source>
        <translation>Sesión establecida</translation>
    </message>
    <message>
        <source>Usage record received</source>
        <translation>Registro de uso recibido</translation>
    </message>
    <message>
        <source>This turn completed</source>
        <translation>Esta ronda ha finalizado</translation>
    </message>
    <message>
        <source>This turn failed</source>
        <translation>Esta ronda ha fallado</translation>
    </message>
    <message>
        <source>Started running a command</source>
        <translation>Comenzando a ejecutar un comando</translation>
    </message>
    <message>
        <source>Command completed</source>
        <translation>Comando completado</translation>
    </message>
    <message>
        <source>Started modifying files</source>
        <translation>Comenzando a modificar archivos</translation>
    </message>
    <message>
        <source>File changes completed</source>
        <translation>Cambios en archivos completados</translation>
    </message>
    <message>
        <source>Reply received</source>
        <translation>Respuesta recibida</translation>
    </message>
    <message>
        <source>Model is thinking</source>
        <translation>El modelo está pensando</translation>
    </message>
    <message>
        <source>Background task notification</source>
        <translation>Notificación de tarea en segundo plano</translation>
    </message>
    <message>
        <source>Consumed tokens %1 (input %2 / output %3) · %4 model calls · %5 tools · %6 seconds elapsed</source>
        <translation>Tokens consumidos %1 (entrada %2 / salida %3) · %4 llamadas al modelo · %5 herramientas · %6 segundos transcurridos</translation>
    </message>
    <message>
        <source>%1 consecutive tool calls without any file change; if this turn times out, it will not auto-resume</source>
        <translation>%1 llamadas consecutivas a herramientas sin cambiar ningún archivo; si esta ronda agota el tiempo, no se reanudará automáticamente</translation>
    </message>
    <message>
        <source>%1 consecutive tool calls with no file changes; treating this as spinning in place and not auto-resuming (to avoid burning more tokens)</source>
        <translation>%1 llamadas consecutivas a herramientas sin ningún cambio en archivos; se considera un bucle sin avance y no se reanudará automáticamente (para no consumir más tokens)</translation>
    </message>
    <message>
        <source>Execution timed out (over %1 seconds accumulated outside tool execution; last event: %2; %3)</source>
        <translation>Tiempo de ejecución agotado (más de %1 segundos acumulados fuera de la ejecución de herramientas; último evento: %2; %3)</translation>
    </message>
    <message>
        <source>. Send &quot;Continue&quot; to keep going</source>
        <translation>. Envía «Continuar» para seguir</translation>
    </message>
    <message>
        <source>Execution timed out (no output for over %1 seconds; last event: %2; unfinished tools: %3; %4 seconds elapsed this round; %5)</source>
        <translation>Tiempo de ejecución agotado (sin salida durante más de %1 segundos; último evento: %2; herramientas sin terminar: %3; %4 segundos transcurridos en esta ronda; %5)</translation>
    </message>
    <message>
        <source>Tool execution timed out (no completion event after over %1 seconds; last event: %2; %3)</source>
        <translation>Tiempo de ejecución de herramienta agotado (sin evento de finalización tras más de %1 segundos; último evento: %2; %3)</translation>
    </message>
</context>
<context>
    <name>HexEditor</name>
    <message>
        <source>Cannot open file: </source>
        <translation>No se puede abrir el archivo: </translation>
    </message>
    <message>
        <source>File has no associated path</source>
        <translation>El archivo no tiene una ruta asociada</translation>
    </message>
    <message>
        <source>Cannot write file: </source>
        <translation>No se puede escribir el archivo: </translation>
    </message>
</context>
<context>
    <name>HttpStreamTransport</name>
    <message>
        <source>Canceled: the certificate fingerprint of the first connection was not trusted, so the request was not sent.</source>
        <translation>Cancelado: no se confió en la huella del certificado de la primera conexión, así que la solicitud no se envió.</translation>
    </message>
    <message>
        <source>Aborted: the certificate fingerprint was not updated, so this request was not sent.</source>
        <translation>Abortado: no se actualizó la huella del certificado, así que esta solicitud no se envió.</translation>
    </message>
    <message>
        <source>Request failed (%1); retrying in %2 s (attempt %3/%4)</source>
        <translation>La solicitud falló (%1); reintentando en %2 s (intento %3/%4)</translation>
    </message>
    <message>
        <source>Connection idle timeout (no data for over %1 s)</source>
        <translation>Tiempo de espera inactivo de la conexión (sin datos durante más de %1 s)</translation>
    </message>
    <message>
        <source>Failed to parse the response</source>
        <translation>Error al analizar la respuesta</translation>
    </message>
    <message>
        <source>The response contains no usable content</source>
        <translation>La respuesta no contiene contenido utilizable</translation>
    </message>
    <message>
        <source>Response too large (over %1 MB), aborted</source>
        <translation>Respuesta demasiado grande (más de %1 MB), abortada</translation>
    </message>
    <message>
        <source>The API returned an unknown error</source>
        <translation>La API devolvió un error desconocido</translation>
    </message>
</context>
<context>
    <name>IndexBuilder</name>
    <message>
        <source>Cannot read index file: </source>
        <translation>No se puede leer el archivo de índice: </translation>
    </message>
    <message>
        <source>Cannot write index file: </source>
        <translation>No se puede escribir el archivo de índice: </translation>
    </message>
    <message>
        <source>Failed to write index file: </source>
        <translation>Error al escribir el archivo de índice: </translation>
    </message>
</context>
<context>
    <name>LspClient</name>
    <message>
        <source>No LSP server program configured</source>
        <translation>No hay programa de servidor LSP configurado</translation>
    </message>
    <message>
        <source>Failed to start the LSP server: %1</source>
        <translation>No se pudo iniciar el servidor LSP: %1</translation>
    </message>
    <message>
        <source>The LSP server exited</source>
        <translation>El servidor LSP se ha cerrado</translation>
    </message>
    <message>
        <source>The LSP server exited unexpectedly (code=%1)</source>
        <translation>El servidor LSP se cerró de forma inesperada (code=%1)</translation>
    </message>
    <message>
        <source>LSP initialization timed out</source>
        <translation>Se agotó el tiempo de inicialización de LSP</translation>
    </message>
    <message>
        <source>The LSP server stopped</source>
        <translation>El servidor LSP se ha detenido</translation>
    </message>
    <message>
        <source>LSP initialization failed: %1</source>
        <translation>Error de inicialización de LSP: %1</translation>
    </message>
</context>
<context>
    <name>LspManager</name>
    <message>
        <source>clangd not found; C/C++ diagnostics are disabled</source>
        <translation>No se encontró clangd; los diagnósticos de C/C++ están desactivados</translation>
    </message>
    <message>
        <source>clangd ready (diagnostics/hover/completion/rename)</source>
        <translation>clangd listo (diagnósticos/sugerencias/completado/cambio de nombre)</translation>
    </message>
    <message>
        <source>Failed to start clangd: %1</source>
        <translation>No se pudo iniciar clangd: %1</translation>
    </message>
</context>
<context>
    <name>MainWindow</name>
    <message>
        <source>Directory</source>
        <translation>Directorio</translation>
    </message>
    <message>
        <source>Close File</source>
        <translation>Cerrar archivo</translation>
    </message>
    <message>
        <source>Filter symbols (by name)</source>
        <translation>Filtrar símbolos (por nombre)</translation>
    </message>
    <message>
        <source>Filter file names (e.g. *.java)</source>
        <translation>Filtrar nombres de archivo (p. ej. *.java)</translation>
    </message>
    <message>
        <source>Name</source>
        <translation>Nombre</translation>
    </message>
    <message>
        <source>Type</source>
        <translation>Tipo</translation>
    </message>
    <message>
        <source>Line</source>
        <translation>Línea</translation>
    </message>
    <message>
        <source>Files</source>
        <translation>Archivos</translation>
    </message>
    <message>
        <source>Content</source>
        <translation>Contenido</translation>
    </message>
    <message>
        <source>Symbols</source>
        <translation>Símbolos</translation>
    </message>
    <message>
        <source>Files</source>
        <comment>file list tab</comment>
        <translation>Archivos</translation>
    </message>
    <message>
        <source>Current File Symbols</source>
        <translation>Símbolos del archivo actual</translation>
    </message>
    <message>
        <source>Search Results</source>
        <translation>Resultados de búsqueda</translation>
    </message>
    <message>
        <source>TLS certificate fingerprint changed</source>
        <translation>La huella del certificado TLS ha cambiado</translation>
    </message>
    <message>
        <source>The public key fingerprint of the certificate presented in the TLS handshake with %1 does not match the saved value; the request was aborted before the API key and source code were sent.

This may be a server-certificate renewal or a CDN node switch, but it may also mean the connection is being replaced by an intermediate gateway. Assess the risk before deciding whether to update the fingerprint.</source>
        <translation>La huella de clave pública del certificado presentado en el handshake TLS con %1 no coincide con el valor guardado; la solicitud se abortó antes de enviar la clave de API y el código fuente.

Puede ser una renovación del certificado del servidor o un cambio de nodo CDN, pero también puede significar que una puerta intermedia sustituye la conexión. Valore el riesgo antes de decidir si actualizar la huella.</translation>
    </message>
    <message>
        <source>Review differences and decide…</source>
        <translation>Ver diferencias y decidir…</translation>
    </message>
    <message>
        <source>Abort (recommended)</source>
        <translation>Abortar (recomendado)</translation>
    </message>
    <message>
        <source>Certificate fingerprint updated</source>
        <translation>Huella del certificado actualizada</translation>
    </message>
    <message>
        <source>Saved the fingerprint of this certificate; retrying the request.</source>
        <translation>Se guardó la huella de este certificado; reintentando la solicitud.</translation>
    </message>
    <message>
        <source>The AI asks to apply the changes staged in this turn:

%1</source>
        <translation>La IA solicita aplicar los cambios preparados en este turno:

%1</translation>
    </message>
    <message>
        <source>

Model note: %1</source>
        <translation>

Nota del modelo: %1</translation>
    </message>
    <message>
        <source>

Once confirmed, the changes are written to disk immediately and the AI can keep building or testing within the same answer.</source>
        <translation>

Una vez confirmado, los cambios se escriben en disco de inmediato y la IA puede seguir compilando o ejecutando pruebas en la misma respuesta.</translation>
    </message>
    <message>
        <source>Apply AI changes</source>
        <translation>Aplicar cambios de la IA</translation>
    </message>
    <message>
        <source>This answer has reached its call budget: %1.

</source>
        <translation>Esta respuesta ha alcanzado su presupuesto de llamadas: %1.

</translation>
    </message>
    <message>
        <source>%1 rounds of tool calls have been made, with %2 input tokens in total.

</source>
        <translation>Se han realizado %1 rondas de llamadas a herramientas, con %2 tokens de entrada en total.

</translation>
    </message>
    <message>
        <source>Budget extensions: %1/%2 used, %3 remaining.

</source>
        <translation>Ampliaciones de presupuesto: %1/%2 usadas, %3 restantes.

</translation>
    </message>
    <message>
        <source>The recommended number of budget extensions (%1) has been exceeded. Continuing will still extend the budget, but the cost will rise noticeably; the decision is yours.

</source>
        <translation>Se ha superado el número recomendado de ampliaciones del presupuesto (%1). Continuar seguirá ampliando el presupuesto, pero el coste aumentará notablemente; la decisión es tuya.

</translation>
    </message>
    <message>
        <source>&quot;Continue&quot; adds budget and keeps going; &quot;Stop and summarize&quot; makes the model wrap up with the results it already has.</source>
        <translation>«Continuar» añade presupuesto y sigue adelante; «Detener y resumir» hace que el modelo cierre la respuesta con los resultados que ya tiene.</translation>
    </message>
    <message>
        <source>The AI call budget has been reached</source>
        <translation>Se alcanzó el presupuesto de llamadas de la IA</translation>
    </message>
    <message>
        <source>Continue</source>
        <translation>Continuar</translation>
    </message>
    <message>
        <source>Continue (beyond recommended extensions)</source>
        <translation>Continuar (más allá de las ampliaciones recomendadas)</translation>
    </message>
    <message>
        <source>Stop and summarize</source>
        <translation>Detener y resumir</translation>
    </message>
    <message>
        <source>AI Assistant</source>
        <translation>Asistente de IA</translation>
    </message>
    <message>
        <source>Panels</source>
        <translation>Paneles</translation>
    </message>
    <message>
        <source>&amp;File</source>
        <translation>&amp;Archivo</translation>
    </message>
    <message>
        <source>Open Directory...</source>
        <translation>Abrir directorio...</translation>
    </message>
    <message>
        <source>Recent Directories</source>
        <translation>Directorios recientes</translation>
    </message>
    <message>
        <source>Open File...</source>
        <translation>Abrir archivo...</translation>
    </message>
    <message>
        <source>Close Directory</source>
        <translation>Cerrar directorio</translation>
    </message>
    <message>
        <source>Save File</source>
        <translation>Guardar archivo</translation>
    </message>
    <message>
        <source>Exit</source>
        <translation>Salir</translation>
    </message>
    <message>
        <source>&amp;Index</source>
        <translation>Índice(&amp;I)</translation>
    </message>
    <message>
        <source>Reindex Current File</source>
        <translation>Reindexar el archivo actual</translation>
    </message>
    <message>
        <source>Rebuild Index</source>
        <translation>Reconstruir el índice</translation>
    </message>
    <message>
        <source>&amp;Language</source>
        <translation>Idioma(&amp;L)</translation>
    </message>
    <message>
        <source>Simplified Chinese</source>
        <translation>Chino simplificado</translation>
    </message>
    <message>
        <source>English</source>
        <translation>Inglés</translation>
    </message>
    <message>
        <source>Español</source>
        <translation>Español</translation>
    </message>
    <message>
        <source>Português</source>
        <translation>Portugués</translation>
    </message>
    <message>
        <source>AI(&amp;A)</source>
        <translation>&amp;IA</translation>
    </message>
    <message>
        <source>Explain selected code</source>
        <translation>Explicar el código seleccionado</translation>
    </message>
    <message>
        <source>Edit history...</source>
        <translation>Historial de cambios...</translation>
    </message>
    <message>
        <source>Custom commands</source>
        <translation>Comandos personalizados</translation>
    </message>
    <message>
        <source>Roll back to checkpoint...</source>
        <translation>Revertir a un punto de control...</translation>
    </message>
    <message>
        <source>Resume unfinished run...</source>
        <translation>Reanudar ejecución pendiente...</translation>
    </message>
    <message>
        <source>AI Settings...</source>
        <translation>Configuración de IA...</translation>
    </message>
    <message>
        <source>AI Model Settings...</source>
        <translation>Configuración de modelos de IA...</translation>
    </message>
    <message>
        <source>Command allow list...</source>
        <translation>Lista de comandos permitidos...</translation>
    </message>
    <message>
        <source>Verify changes (build / test)</source>
        <translation>Verificar cambios (compilar / probar)</translation>
    </message>
    <message>
        <source>AI backend</source>
        <translation>Backend de IA</translation>
    </message>
    <message>
        <source>External command</source>
        <translation>Comando externo</translation>
    </message>
    <message>
        <source>OpenAI-compatible API</source>
        <translation>API compatible con OpenAI</translation>
    </message>
    <message>
        <source>tokens %1 (input %2 / output %3)</source>
        <translation>tokens %1 (entrada %2 / salida %3)</translation>
    </message>
    <message>
        <source>tokens not reported</source>
        <translation>tokens no informados</translation>
    </message>
    <message>
        <source>This turn: %1 · %2 tool calls</source>
        <translation>Este turno: %1 · %2 llamadas a herramientas</translation>
    </message>
    <message>
        <source> · %1 rounds</source>
        <translation> · %1 rondas</translation>
    </message>
    <message>
        <source>(average input per round %1)</source>
        <translation>(entrada media por ronda %1)</translation>
    </message>
    <message>
        <source> · %1 s active</source>
        <translation> · %1 s activos</translation>
    </message>
    <message>
        <source> · including %1 s waiting for confirmations</source>
        <translation> · incluye %1 s de espera de confirmaciones</translation>
    </message>
    <message>
        <source> · Cache hits %1 (%2%)</source>
        <translation> · Aciertos de caché %1 (%2 %)</translation>
    </message>
    <message>
        <source> · Estimated cost ¥%1</source>
        <translation> · Coste estimado ¥%1</translation>
    </message>
    <message>
        <source>%1 s</source>
        <translation>%1 s</translation>
    </message>
    <message>
        <source>%1 min</source>
        <translation>%1 min</translation>
    </message>
    <message>
        <source>%1 h %2 min</source>
        <translation>%1 h %2 min</translation>
    </message>
    <message>
        <source>Today: input %1</source>
        <translation>Hoy: entrada %1</translation>
    </message>
    <message>
        <source> / %1</source>
        <translation> / %1</translation>
    </message>
    <message>
        <source> · Active %1</source>
        <translation> · Activo %1</translation>
    </message>
    <message>
        <source>Request completed · this round took %1</source>
        <translation>Solicitud completada · esta ronda tardó %1</translation>
    </message>
    <message>
        <source>Re-read %1 KB</source>
        <translation>Releído %1 KB</translation>
    </message>
    <message>
        <source>Repeated calls %1 times (%2 KB)</source>
        <translation>Llamadas repetidas %1 veces (%2 KB)</translation>
    </message>
    <message>
        <source>Command output %1 KB</source>
        <translation>Salida del comando %1 KB</translation>
    </message>
    <message>
        <source>%1 files changed on disk externally</source>
        <translation>%1 archivos modificados externamente en disco</translation>
    </message>
    <message>
        <source>Syntax checks %1 (failed %2, fixed in round %3)</source>
        <translation>Comprobaciones de sintaxis %1 (fallidas %2, corregidas en la ronda %3)</translation>
    </message>
    <message>
        <source>Needs confirmation %1 times</source>
        <translation>Requiere confirmación %1 veces</translation>
    </message>
    <message>
        <source>Cost summary for this round: %1</source>
        <translation>Resumen de coste de esta ronda: %1</translation>
    </message>
    <message>
        <source>Input per round: %1 (peak %2 tokens)</source>
        <translation>Entrada por ronda: %1 (pico %2 tokens)</translation>
    </message>
    <message>
        <source>Cache hit per round: %1%</source>
        <translation>Aciertos de caché por ronda: %1%</translation>
    </message>
    <message>
        <source> (round %1 dropped %2 percentage points; history compaction likely broke the prefix cache)</source>
        <translation> (la ronda %1 cayó %2 puntos porcentuales; la compactación del historial probablemente rompió la caché de prefijo)</translation>
    </message>
    <message>
        <source>Run suspended</source>
        <translation>Ejecución suspendida</translation>
    </message>
    <message>
        <source>This answer reached the run limit and progress has been saved.
Continue the unfinished part now?</source>
        <translation>Esta respuesta alcanzó el límite de ejecución y el progreso se ha guardado.
¿Continuar ahora la parte pendiente?</translation>
    </message>
    <message>
        <source>Failed: </source>
        <translation>Error: </translation>
    </message>
    <message>
        <source>&amp;View</source>
        <translation>Vista(&amp;V)</translation>
    </message>
    <message>
        <source>Word Wrap</source>
        <translation>Ajuste de línea</translation>
    </message>
    <message>
        <source>Toolbar</source>
        <translation>Barra de herramientas</translation>
    </message>
    <message>
        <source>Back (Alt+←)</source>
        <translation>Atrás (Alt+←)</translation>
    </message>
    <message>
        <source>Forward (Alt+→)</source>
        <translation>Adelante (Alt+→)</translation>
    </message>
    <message>
        <source>Search text</source>
        <translation>Texto de búsqueda</translation>
    </message>
    <message>
        <source>Current File</source>
        <translation>Archivo actual</translation>
    </message>
    <message>
        <source>Current Subdirectory</source>
        <translation>Subdirectorio actual</translation>
    </message>
    <message>
        <source>All Files</source>
        <translation>Todos los archivos</translation>
    </message>
    <message>
        <source>Case Sensitive</source>
        <translation>Distinguir mayúsculas</translation>
    </message>
    <message>
        <source>Whole Word</source>
        <translation>Palabra completa</translation>
    </message>
    <message>
        <source>Auto-save Workspace</source>
        <translation>Guardar espacio de trabajo</translation>
    </message>
    <message>
        <source>When enabled, the last used directory is reopened automatically on next launch, along with its open files and cursor positions.</source>
        <translation>Si está activado, el último directorio usado se abrirá automáticamente al iniciar, junto con sus archivos abiertos y posiciones del cursor.</translation>
    </message>
    <message>
        <source>Search (F3)</source>
        <translation>Buscar (F3)</translation>
    </message>
    <message>
        <source>Previous (F4)</source>
        <translation>Anterior (F4)</translation>
    </message>
    <message>
        <source>Find (Ctrl+F)</source>
        <translation>Buscar (Ctrl+F)</translation>
    </message>
    <message>
        <source>Replace</source>
        <translation>Reemplazar</translation>
    </message>
    <message>
        <source>Find and replace (Ctrl+H)</source>
        <translation>Buscar y reemplazar (Ctrl+H)</translation>
    </message>
    <message>
        <source>Go To (F5)</source>
        <translation>Ir a (F5)</translation>
    </message>
    <message>
        <source>Wrap long lines to the window width in the text editor (Alt+Z)</source>
        <translation>Ajusta las líneas largas al ancho de la ventana en el editor de texto (Alt+Z)</translation>
    </message>
    <message>
        <source>HEX(F10)</source>
        <translation>HEX(F10)</translation>
    </message>
    <message>
        <source>Actual Pixels(F9)</source>
        <translation>Píxeles reales(F9)</translation>
    </message>
    <message>
        <source>Browser (F11)</source>
        <translation>Navegador (F11)</translation>
    </message>
    <message>
        <source>Open the current HTML file in an external browser (F11)</source>
        <translation>Abrir el archivo HTML actual en un navegador externo (F11)</translation>
    </message>
    <message>
        <source>Format Code (F6)</source>
        <translation>Formatear código (F6)</translation>
    </message>
    <message>
        <source>astyle not found; click to see installation instructions</source>
        <translation>No se encontró astyle; haga clic para ver cómo instalarlo</translation>
    </message>
    <message>
        <source>Format the current code with astyle: %1</source>
        <translation>Formatear el código actual con astyle: %1</translation>
    </message>
    <message>
        <source>Indexing %v / %m files</source>
        <translation>Indexando %v / %m archivos</translation>
    </message>
    <message>
        <source>The last used directory no longer exists: %1</source>
        <translation>El último directorio usado ya no existe: %1</translation>
    </message>
    <message>
        <source>clangd is not ready; cannot rename the symbol</source>
        <translation>clangd no está listo; no se puede cambiar el nombre del símbolo</translation>
    </message>
    <message>
        <source>Rename symbol</source>
        <translation>Cambiar nombre de símbolo</translation>
    </message>
    <message>
        <source>Rename &quot;%1&quot; to:</source>
        <translation>Cambiar el nombre de «%1» a:</translation>
    </message>
    <message>
        <source>clangd returned no applicable rename result</source>
        <translation>clangd no devolvió ningún resultado de cambio de nombre aplicable</translation>
    </message>
    <message>
        <source>Confirm rename</source>
        <translation>Confirmar cambio de nombre</translation>
    </message>
    <message>
        <source>Rename symbol &quot;%1&quot; to &quot;%2&quot;; this affects %3 files and %4 edits.
Confirm to write to disk immediately; Ctrl+Z can undo per file.</source>
        <translation>Cambiar el nombre del símbolo «%1» a «%2»; afecta a %3 archivos y %4 modificaciones.
Al confirmar se escribirá inmediatamente en disco; Ctrl+Z puede deshacer archivo por archivo.</translation>
    </message>
    <message>
        <source>Renamed &quot;%1&quot; -&gt; &quot;%2&quot;; updated %3 files</source>
        <translation>Se cambió «%1» → «%2»; se actualizaron %3 archivos</translation>
    </message>
    <message>
        <source>Failed to rename some files</source>
        <translation>No se pudieron cambiar algunos archivos</translation>
    </message>
    <message>
        <source>Select some code in the editor first</source>
        <translation>Seleccione primero código en el editor</translation>
    </message>
    <message>
        <source>Please explain what this code does.</source>
        <translation>Explique qué hace este código.</translation>
    </message>
    <message>
        <source>&quot;%1&quot; login; echo; echo &quot;Press Enter to close this window once you are logged in&quot;; read</source>
        <translation>&quot;%1&quot; login; echo; echo &quot;Pulse Intro para cerrar esta ventana cuando haya iniciado sesión&quot;; read</translation>
    </message>
    <message>
        <source>AI Sign-in</source>
        <translation>Inicio de sesión de IA</translation>
    </message>
    <message>
        <source>Command %1 was not found. Check the command in AI Settings or switch to another backend.</source>
        <translation>No se encontró el comando %1. Revise el comando en Ajustes de IA o cambie a otro backend.</translation>
    </message>
    <message>
        <source>Checking AI sign-in status…</source>
        <translation>Comprobando el inicio de sesión de la IA…</translation>
    </message>
    <message>
        <source>traecli is not signed in, so the AI request cannot be sent.</source>
        <translation>traecli no ha iniciado sesión, por lo que no se puede enviar la solicitud de IA.</translation>
    </message>
    <message>
        <source>Click &quot;Sign in&quot; to open a terminal running traecli login; resend your question after signing in.</source>
        <translation>Haga clic en «Iniciar sesión» para abrir una terminal con traecli login; vuelva a enviar la pregunta tras iniciar sesión.</translation>
    </message>
    <message>
        <source>Sign in</source>
        <translation>Iniciar sesión</translation>
    </message>
    <message>
        <source>Cancel</source>
        <translation>Cancelar</translation>
    </message>
    <message>
        <source>Could not open a terminal automatically. Run manually: %1 login</source>
        <translation>No se pudo abrir una terminal automáticamente. Ejecute manualmente: %1 login</translation>
    </message>
    <message>
        <source>Sign-in terminal opened. Complete the sign-in, then resend your question.</source>
        <translation>Se abrió la terminal de inicio de sesión. Complete el inicio de sesión y vuelva a enviar la pregunta.</translation>
    </message>
    <message>
        <source>(Put .md files in .handhammer/commands/)</source>
        <translation>(Coloca archivos .md en .handhammer/commands/)</translation>
    </message>
    <message>
        <source>The previous request is still running</source>
        <translation>La solicitud anterior aún está en curso</translation>
    </message>
    <message>
        <source>Please enter a question</source>
        <translation>Introduzca una pregunta</translation>
    </message>
    <message>
        <source>Expanded custom command /%1</source>
        <translation>Comando personalizado expandido /%1</translation>
    </message>
    <message>
        <source>Preparing the request…</source>
        <translation>Preparando la solicitud…</translation>
    </message>
    <message>
        <source>Canceled</source>
        <translation>Cancelado</translation>
    </message>
    <message>
        <source>%1 unfinished AI run(s) can be resumed from &quot;AI → Resume unfinished run&quot;</source>
        <translation>Hay %1 ejecuciones de IA pendientes; puedes reanudarlas en «AI → Reanudar ejecución pendiente»</translation>
    </message>
    <message>
        <source>Open a project directory first</source>
        <translation>Abre primero un directorio de proyecto</translation>
    </message>
    <message>
        <source>Resume unfinished run</source>
        <translation>Reanudar ejecución pendiente</translation>
    </message>
    <message>
        <source>Failed to read the run record: %1</source>
        <translation>No se pudo leer el registro de ejecución: %1</translation>
    </message>
    <message>
        <source>There is no resumable AI run in this project.</source>
        <translation>No hay ninguna ejecución de IA reanudable en este proyecto.</translation>
    </message>
    <message>
        <source>Updated</source>
        <translation>Actualizado</translation>
    </message>
    <message>
        <source>Status</source>
        <translation>Estado</translation>
    </message>
    <message>
        <source>Rounds</source>
        <translation>Rondas</translation>
    </message>
    <message>
        <source>Suspend reason</source>
        <translation>Motivo de suspensión</translation>
    </message>
    <message>
        <source>Run</source>
        <translation>Ejecución</translation>
    </message>
    <message>
        <source>Interrupted</source>
        <translation>Interrumpida</translation>
    </message>
    <message>
        <source>Suspended</source>
        <translation>Suspendida</translation>
    </message>
    <message>
        <source>Resume run</source>
        <translation>Reanudar ejecución</translation>
    </message>
    <message>
        <source>This run has already finished; there is nothing to resume.</source>
        <translation>Esta ejecución ya ha terminado; no hay nada que reanudar.</translation>
    </message>
    <message>
        <source>This run was produced by the &quot;%1&quot; backend and cannot be resumed from the snapshot. Switch back to that backend and run it again.</source>
        <translation>Esta ejecución la produjo el backend «%1» y no se puede reanudar desde la instantánea. Vuelve a ese backend y ejecútala de nuevo.</translation>
    </message>
    <message>
        <source>This run was produced by an API model. Continuing will switch the AI backend to &quot;OpenAI-compatible API&quot; and resume with the saved model configuration.

Continue?</source>
        <translation>Esta ejecución la produjo un modelo de API. Al continuar se cambiará el backend de IA a «API compatible con OpenAI» y se reanudará con la configuración de modelo guardada.

¿Continuar?</translation>
    </message>
    <message>
        <source>Resume run %1 (%2)</source>
        <translation>Reanudar ejecución %1 (%2)</translation>
    </message>
    <message>
        <source>Resume failed: %1</source>
        <translation>Error al reanudar: %1</translation>
    </message>
    <message>
        <source>AI settings saved</source>
        <translation>Configuración de IA guardada</translation>
    </message>
    <message>
        <source>AI model settings saved</source>
        <translation>Configuración de modelos de IA guardada</translation>
    </message>
    <message>
        <source>The context window may be set too large</source>
        <translation>Puede que la ventana de contexto sea demasiado grande</translation>
    </message>
    <message>
        <source>The server reported that the context exceeds the window, but the configured window is %1 tokens and this request is locally estimated at about %2 tokens.

Change the context window of &quot;%3&quot; to %4 tokens?

This only affects that model; you can still adjust it later in &quot;AI Model Settings&quot;.</source>
        <translation>El servidor informó de que el contexto supera la ventana, pero la ventana configurada es de %1 tokens y esta solicitud se estima localmente en unos %2 tokens.

¿Cambiar la ventana de contexto de «%3» a %4 tokens?

Solo afecta a ese modelo; después aún puedes ajustarlo manualmente en «Configuración de modelos de IA».</translation>
    </message>
    <message>
        <source>Adjust window</source>
        <translation>Ajustar ventana</translation>
    </message>
    <message>
        <source>Keep as is</source>
        <translation>Mantener como está</translation>
    </message>
    <message>
        <source>Set the context window of &quot;%1&quot; to %2 tokens</source>
        <translation>Se ajustó la ventana de contexto de «%1» a %2 tokens</translation>
    </message>
    <message>
        <source>Unnamed model</source>
        <translation>Modelo sin nombre</translation>
    </message>
    <message>
        <source>API model</source>
        <translation>Modelo de API</translation>
    </message>
    <message>
        <source>API model · %1</source>
        <translation>Modelo de API · %1</translation>
    </message>
    <message>
        <source>API model · %1 · %2</source>
        <translation>Modelo de API · %1 · %2</translation>
    </message>
    <message>
        <source>External command (not configured)</source>
        <translation>Comando externo (sin configurar)</translation>
    </message>
    <message>
        <source>TRAE CLI</source>
        <translation>TRAE CLI</translation>
    </message>
    <message>
        <source>External command · %1</source>
        <translation>Comando externo · %1</translation>
    </message>
    <message>
        <source>Switch AI backend</source>
        <translation>Cambiar backend de IA</translation>
    </message>
    <message>
        <source>This session has already sent requests. After switching, subsequent requests in this session will use the new AI backend or model; accumulated tool state and cost statistics may no longer match.</source>
        <translation>Esta sesión ya envió solicitudes. Tras el cambio, las siguientes solicitudes de esta sesión usarán el nuevo backend o modelo de IA; el estado de herramientas y las estadísticas de coste acumuladas podrían dejar de coincidir.</translation>
    </message>
    <message>
        <source>From: %1; to: %2</source>
        <translation>De: %1; a: %2</translation>
    </message>
    <message>
        <source>Switch</source>
        <translation>Cambiar</translation>
    </message>
    <message>
        <source>New session and switch</source>
        <translation>Nueva sesión y cambiar</translation>
    </message>
    <message>
        <source>Don&apos;t ask again</source>
        <translation>No volver a preguntar</translation>
    </message>
    <message>
        <source>AI backend: %1</source>
        <translation>Backend de IA: %1</translation>
    </message>
    <message>
        <source>AI backend switched: %1 → %2</source>
        <translation>Backend de IA cambiado: %1 → %2</translation>
    </message>
    <message>
        <source>Switched AI backend: %1</source>
        <translation>Backend de IA cambiado: %1</translation>
    </message>
    <message>
        <source>Switched model: %1</source>
        <translation>Modelo cambiado: %1</translation>
    </message>
    <message>
        <source>AI backend switched to: API model</source>
        <translation>Backend de IA cambiado a: modelo de API</translation>
    </message>
    <message>
        <source>AI backend switched to: TRAE CLI</source>
        <translation>Backend de IA cambiado a: TRAE CLI</translation>
    </message>
    <message>
        <source>TRAE CLI model: default</source>
        <translation>Modelo de TRAE CLI: predeterminado</translation>
    </message>
    <message>
        <source>TRAE CLI model: %1</source>
        <translation>Modelo de TRAE CLI: %1</translation>
    </message>
    <message>
        <source>traecli permission: read-only</source>
        <translation>Permiso de traecli: solo lectura</translation>
    </message>
    <message>
        <source>traecli permission: full access (can read and modify files outside the project)</source>
        <translation>Permiso de traecli: acceso completo (puede leer y modificar archivos fuera del proyecto)</translation>
    </message>
    <message>
        <source>traecli permission: workspace writable</source>
        <translation>Permiso de traecli: escritura en el espacio de trabajo</translation>
    </message>
    <message>
        <source>Cannot create directory: %1</source>
        <translation>No se puede crear el directorio: %1</translation>
    </message>
    <message>
        <source>Cannot read file: %1 (%2)</source>
        <translation>No se puede leer el archivo: %1 (%2)</translation>
    </message>
    <message>
        <source>Command allow list</source>
        <translation>Lista de comandos permitidos</translation>
    </message>
    <message>
        <source>Open a project directory first: the allow list is stored per project, and no command is allowed automatically while no project is open.</source>
        <translation>Abra primero un directorio de proyecto: la lista se guarda por proyecto y, sin un proyecto abierto, no se permite automáticamente ningún comando.</translation>
    </message>
    <message>
        <source>Verify changes</source>
        <translation>Verificar cambios</translation>
    </message>
    <message>
        <source>Open a project directory first.</source>
        <translation>Abra primero un directorio de proyecto.</translation>
    </message>
    <message>
        <source>No CMake build directory was found. Configure it once first, for example:
cmake -B build</source>
        <translation>No se encontró ningún directorio de compilación de CMake. Configure uno primero, por ejemplo:
cmake -B build</translation>
    </message>
    <message>
        <source>The current project is not a CMake project, so it cannot be built or tested yet.</source>
        <translation>El proyecto actual no es un proyecto CMake, por lo que todavía no se puede compilar ni ejecutar pruebas.</translation>
    </message>
    <message>
        <source>
== Verification failed ==</source>
        <translation>
== Verificación fallida ==</translation>
    </message>
    <message>
        <source>
== Verification passed ==</source>
        <translation>
== Verificación superada ==</translation>
    </message>
    <message>
        <source>Verification failed</source>
        <translation>Verificación fallida</translation>
    </message>
    <message>
        <source>Verification passed</source>
        <translation>Verificación superada</translation>
    </message>
    <message>
        <source>
$ %1    (working directory: %2)</source>
        <translation>
$ %1    (directorio de trabajo: %2)</translation>
    </message>
    <message>
        <source>== Exit code 0 ==</source>
        <translation>== Código de salida 0 ==</translation>
    </message>
    <message>
        <source>== Failed (exit code %1) ==</source>
        <translation>== Falló (código de salida %1) ==</translation>
    </message>
    <message>
        <source>== Cannot start: %1 ==</source>
        <translation>== No se pudo iniciar: %1 ==</translation>
    </message>
    <message>
        <source>Roll back to checkpoint</source>
        <translation>Revertir a punto de control</translation>
    </message>
    <message>
        <source>The current project directory is unavailable; workspace checkpoints cannot be used.</source>
        <translation>El directorio del proyecto actual no está disponible; no se pueden usar los puntos de control del espacio de trabajo.</translation>
    </message>
    <message>
        <source>No workspace checkpoints yet.
One is created automatically before each AI request.</source>
        <translation>Aún no hay puntos de control del espacio de trabajo.
Se crea uno automáticamente antes de cada solicitud de IA.</translation>
    </message>
    <message>
        <source>Failed to read checkpoints:
%1</source>
        <translation>No se pudieron leer los puntos de control:
%1</translation>
    </message>
    <message>
        <source>%1  %2  %3</source>
        <translation>%1  %2  %3</translation>
    </message>
    <message>
        <source>Choose a checkpoint to roll back to:
A safety snapshot of the current workspace is created first.</source>
        <translation>Elige un punto de control al que revertir:
Antes de revertir se crea una instantánea de seguridad del espacio de trabajo actual.</translation>
    </message>
    <message>
        <source>Checkpoint %1 no longer exists; cannot roll back.</source>
        <translation>El punto de control %1 ya no existe; no se puede revertir.</translation>
    </message>
    <message>
        <source>Restore the workspace to checkpoint %1 (%2) and truncate the chat history to this request (keep the question and remove the answers after it).

Unsaved editor changes are not saved automatically; clean tabs will be reloaded after the rollback.
Continue?</source>
        <translation>Se restaurará el espacio de trabajo al punto de control %1 (%2) y se truncará el historial de chat hasta esta solicitud (se conserva la pregunta y se eliminan las respuestas posteriores).

Los cambios sin guardar del editor no se guardan automáticamente; las pestañas limpias se recargarán tras revertir.
¿Continuar?</translation>
    </message>
    <message>
        <source>The workspace will be restored to checkpoint %1 (%2).

Unsaved editor changes are not saved automatically; clean tabs that are open will be reloaded after the rollback.
Continue?</source>
        <translation>El espacio de trabajo se restaurará al punto de control %1 (%2).

Los cambios sin guardar del editor no se guardan automáticamente; las pestañas limpias abiertas se recargarán tras la reversión.
¿Continuar?</translation>
    </message>
    <message>
        <source>

For non-git projects, rolling back deletes files created after the snapshot (excluded directories such as .handhammer, build directories and node_modules are unaffected).</source>
        <translation>

En proyectos que no son git, la reversión elimina los archivos creados después de la instantánea (los directorios excluidos como .handhammer, los directorios de compilación y node_modules no se ven afectados).</translation>
    </message>
    <message>
        <source>Confirm rollback</source>
        <translation>Confirmar reversión</translation>
    </message>
    <message>
        <source>Pre-rollback safety snapshot</source>
        <translation>Instantánea de seguridad previa a la reversión</translation>
    </message>
    <message>
        <source>Failed to create the pre-rollback safety snapshot; rollback canceled:
%1</source>
        <translation>No se pudo crear la instantánea de seguridad previa a la reversión; reversión cancelada:
%1</translation>
    </message>
    <message>
        <source>Rollback failed (pre-rollback safety snapshot %1 was kept):
%2</source>
        <translation>Error en la reversión (se conservó la instantánea de seguridad previa %1):
%2</translation>
    </message>
    <message>
        <source>Rolled back to checkpoint %1 (pre-rollback safety snapshot: %2; reloaded %3 files)</source>
        <translation>Revertido al punto de control %1 (instantánea de seguridad previa: %2; %3 archivos recargados)</translation>
    </message>
    <message>
        <source>, and the chat history was truncated to this request</source>
        <translation>, y el historial de chat se truncó hasta esta solicitud</translation>
    </message>
    <message>
        <source>The file was modified by another program</source>
        <translation>El archivo fue modificado por otro programa</translation>
    </message>
    <message>
        <source>The file &quot;%1&quot; was modified by another program after it was opened.

Reloading discards the unsaved changes in the current tab; Force overwrite writes the current tab&apos;s contents back to disk.</source>
        <translation>El archivo «%1» fue modificado por otro programa después de abrirlo.

Recargar descarta los cambios sin guardar de la pestaña actual; Sobrescribir escribe en el disco el contenido de la pestaña actual.</translation>
    </message>
    <message>
        <source>Reload</source>
        <translation>Recargar</translation>
    </message>
    <message>
        <source>Force overwrite</source>
        <translation>Sobrescribir</translation>
    </message>
    <message>
        <source>Reloaded: %1</source>
        <translation>Recargado: %1</translation>
    </message>
    <message>
        <source>Saved: %1</source>
        <translation>Guardado: %1</translation>
    </message>
    <message>
        <source>Index Current File</source>
        <translation>Indexar el archivo actual</translation>
    </message>
    <message>
        <source>Not allowed to delete a file outside the current project: %1</source>
        <translation>No se permite eliminar un archivo fuera del proyecto actual: %1</translation>
    </message>
    <message>
        <source>Target is not a regular file; deletion cancelled: %1</source>
        <translation>El destino no es un archivo normal; se canceló la eliminación: %1</translation>
    </message>
    <message>
        <source>The file was modified externally after the last record: %1</source>
        <translation>El archivo se modificó externamente después del último registro: %1</translation>
    </message>
    <message>
        <source>Delete file</source>
        <translation>Eliminar archivo</translation>
    </message>
    <message>
        <source>The content of &quot;%1&quot; has been modified externally since the last record.
Deleting it will lose those changes. Delete anyway?</source>
        <translation>El contenido de «%1» se ha modificado externamente desde el último registro.
Si lo elimina, perderá esos cambios. ¿Eliminar de todos modos?</translation>
    </message>
    <message>
        <source>Cannot delete file: %1</source>
        <translation>No se puede eliminar el archivo: %1</translation>
    </message>
    <message>
        <source>Deleted the file created by AI: %1</source>
        <translation>Se eliminó el archivo creado por la IA: %1</translation>
    </message>
    <message>
        <source>Deleted file: %1</source>
        <translation>Se eliminó el archivo: %1</translation>
    </message>
    <message>
        <source>Open with System Program</source>
        <translation>Abrir con el programa del sistema</translation>
    </message>
    <message>
        <source>Open this file with the system default application</source>
        <translation>Abrir este archivo con la aplicación predeterminada del sistema</translation>
    </message>
    <message>
        <source>Update Index</source>
        <translation>Actualizar índice</translation>
    </message>
    <message>
        <source>Add to Index</source>
        <translation>Añadir al índice</translation>
    </message>
    <message>
        <source>Clear project index…</source>
        <translation>Borrar índice del proyecto…</translation>
    </message>
    <message>
        <source>Delete the index file and clear symbol records; you can rebuild at any time</source>
        <translation>Eliminar el archivo de índice y borrar los registros de símbolos; puedes reconstruirlo en cualquier momento</translation>
    </message>
    <message>
        <source>Remove This Directory&apos;s Index</source>
        <translation>Quitar el índice de este directorio</translation>
    </message>
    <message>
        <source>Please open a directory first</source>
        <translation>Abra primero un directorio</translation>
    </message>
    <message>
        <source>There are no indexable source files in this directory.</source>
        <translation>No hay archivos de código indexables en este directorio.</translation>
    </message>
    <message>
        <source>This directory has %1 source files, exceeding the per-operation limit of %2. Cannot add.
Please choose a smaller subdirectory.</source>
        <translation>Este directorio contiene %1 archivos de código, lo que supera el límite por operación de %2. No se puede añadir.
Elija un subdirectorio más pequeño.</translation>
    </message>
    <message>
        <source>Indexing canceled. Finished work has been saved; you can continue next time.</source>
        <translation>Indexación cancelada. Lo completado se ha guardado; puede continuar la próxima vez.</translation>
    </message>
    <message>
        <source>Added to index: %1 files / %2 keywords</source>
        <translation>Añadido al índice: %1 archivos / %2 palabras clave</translation>
    </message>
    <message>
        <source>Merged the directory index left over from last time</source>
        <translation>Se fusionó el índice de directorio pendiente de la vez anterior</translation>
    </message>
    <message>
        <source>Index incomplete</source>
        <translation>Índice incompleto</translation>
    </message>
    <message>
        <source>Creating the index was not finished last time. Continue?</source>
        <translation>La creación del índice no terminó la última vez. ¿Continuar?</translation>
    </message>
    <message>
        <source>Yes</source>
        <translation>Sí</translation>
    </message>
    <message>
        <source>No</source>
        <translation>No</translation>
    </message>
    <message>
        <source>Discarded the incomplete index. You can rebuild it later.</source>
        <translation>Se descartó el índice incompleto. Puede reconstruirlo más tarde.</translation>
    </message>
    <message>
        <source>Continuing indexing: %1 files already done</source>
        <translation>Continuando la indexación: %1 archivos ya completados</translation>
    </message>
    <message>
        <source>The project root index cannot be removed</source>
        <translation>No se puede quitar el índice del directorio raíz del proyecto</translation>
    </message>
    <message>
        <source>Removed index of directory: %1 (%2 files)</source>
        <translation>Índice del directorio eliminado: %1 (%2 archivos)</translation>
    </message>
    <message>
        <source>This project has no index to clear</source>
        <translation>Este proyecto no tiene ningún índice que borrar</translation>
    </message>
    <message>
        <source>Clear project index</source>
        <translation>Borrar índice del proyecto</translation>
    </message>
    <message>
        <source>Clear the index for the current project?

This deletes the index file and %1 symbol records (across %2 files). You can rebuild it later with &quot;Rebuild index&quot;.</source>
        <translation>¿Borrar el índice del proyecto actual?

Esto elimina el archivo de índice y %1 registros de símbolos (en %2 archivos). Puedes reconstruirlo después con «Reconstruir el índice».</translation>
    </message>
    <message>
        <source>Failed to delete the index file: %1</source>
        <translation>No se pudo eliminar el archivo de índice: %1</translation>
    </message>
    <message>
        <source>Project index cleared (previously %1 symbols); use &quot;Rebuild index&quot; to restore it</source>
        <translation>Índice del proyecto borrado (antes %1 símbolos); usa «Reconstruir el índice» para restaurarlo</translation>
    </message>
    <message>
        <source>  [Indexed]</source>
        <translation>  [Indexado]</translation>
    </message>
    <message>
        <source>This directory is indexed; right-click to remove its index</source>
        <translation>Este directorio está indexado; haga clic derecho para quitar su índice</translation>
    </message>
    <message>
        <source>  [Partial index]</source>
        <translation>  [Índice parcial]</translation>
    </message>
    <message>
        <source>Only some of the subdirectories of this directory are indexed</source>
        <translation>Solo algunos subdirectorios de este directorio están indexados</translation>
    </message>
    <message>
        <source>Creating index</source>
        <translation>Creando índice</translation>
    </message>
    <message>
        <source>Creating index: %1</source>
        <translation>Creando índice: %1</translation>
    </message>
    <message>
        <source>Index created: %1</source>
        <translation>Índice creado: %1</translation>
    </message>
    <message>
        <source>Reindexed: %1</source>
        <translation>Reindexado: %1</translation>
    </message>
    <message>
        <source>Select Directory</source>
        <translation>Seleccionar directorio</translation>
    </message>
    <message>
        <source>HandHammer — %1</source>
        <translation>HandHammer — %1</translation>
    </message>
    <message>
        <source>Opening directory, please wait...</source>
        <translation>Abriendo el directorio, espere...</translation>
    </message>
    <message>
        <source>Opening</source>
        <translation>Abriendo</translation>
    </message>
    <message>
        <source>Opened directory: </source>
        <translation>Directorio abierto: </translation>
    </message>
    <message>
        <source>The index may be out of date</source>
        <translation>Es posible que el índice esté desactualizado</translation>
    </message>
    <message>
        <source>%1 files modified</source>
        <translation>%1 archivos modificados</translation>
    </message>
    <message>
        <source>%1 files deleted</source>
        <translation>%1 archivos eliminados</translation>
    </message>
    <message>
        <source>%1 files added</source>
        <translation>%1 archivos añadidos</translation>
    </message>
    <message>
        <source> etc.</source>
        <translation> etc.</translation>
    </message>
    <message>
        <source>The disk contents do not match the index</source>
        <translation>El contenido del disco no coincide con el índice</translation>
    </message>
    <message>
        <source>The index is out of sync with the disk (%1).
Update the index?</source>
        <translation>Se detectó una diferencia entre el índice y el disco (%1).
¿Actualizar el índice?</translation>
    </message>
    <message>
        <source>Loaded index: %1 files / %2 keywords</source>
        <translation>Índice cargado: %1 archivos / %2 palabras clave</translation>
    </message>
    <message>
        <source>No directory is currently open</source>
        <translation>No hay ningún directorio abierto</translation>
    </message>
    <message>
        <source>Directory closed</source>
        <translation>Directorio cerrado</translation>
    </message>
    <message>
        <source>Index complete: %1 files / %2 keywords in %3 s → %4</source>
        <translation>Índice completado: %1 archivos / %2 palabras clave en %3 s → %4</translation>
    </message>
    <message>
        <source>Scanning directories...</source>
        <translation>Escaneando directorios...</translation>
    </message>
    <message>
        <source>Scanning files %1 / %2</source>
        <translation>Escaneando archivos %1 / %2</translation>
    </message>
    <message>
        <source>Updating the index automatically…</source>
        <translation>Actualizando el índice automáticamente…</translation>
    </message>
    <message>
        <source>%1 files are out of sync with the index; re-parsing them in the background.</source>
        <translation>%1 archivos no coinciden con el índice; se están reanalizando en segundo plano.</translation>
    </message>
    <message>
        <source>Index updated automatically: %1 added, %2 modified, %3 deleted</source>
        <translation>Índice actualizado automáticamente: %1 añadidos, %2 modificados, %3 eliminados</translation>
    </message>
    <message>
        <source>No previous location to go back to</source>
        <translation>No hay una ubicación anterior a la que volver</translation>
    </message>
    <message>
        <source>Back: %1 : %2</source>
        <translation>Atrás: %1 : %2</translation>
    </message>
    <message>
        <source>Forward: %1 : %2</source>
        <translation>Adelante: %1 : %2</translation>
    </message>
    <message>
        <source>%1 : %2 — %3</source>
        <translation>%1 : %2 — %3</translation>
    </message>
    <message>
        <source>Opened: %1</source>
        <translation>Abierto: %1</translation>
    </message>
    <message>
        <source>&quot;%1&quot; not found in the index</source>
        <translation>No se encontró &quot;%1&quot; en el índice</translation>
    </message>
    <message>
        <source>Prototype</source>
        <translation>Prototipo</translation>
    </message>
    <message>
        <source>Definition</source>
        <translation>Definición</translation>
    </message>
    <message>
        <source>Go to %1: %2 — %3 : %4</source>
        <translation>Ir a %1: %2 — %3 : %4</translation>
    </message>
    <message>
        <source>%2 for &quot;%1&quot; (%3 matches)</source>
        <translation>%2 de &quot;%1&quot; (%3 coincidencias)</translation>
    </message>
    <message>
        <source>Found %2 %3 for &quot;%1&quot;. Choose one from the list above.</source>
        <translation>Se encontraron %2 %3 para &quot;%1&quot;. Elija uno en la lista de arriba.</translation>
    </message>
    <message>
        <source>Go to member definition: %1.%2 — %3 : %4</source>
        <translation>Ir a la definición del miembro: %1.%2 — %3 : %4</translation>
    </message>
    <message>
        <source>The index is not ready yet. Please try again later.</source>
        <translation>El índice aún no está listo. Inténtelo de nuevo más tarde.</translation>
    </message>
    <message>
        <source>Searching for callers of &quot;%1&quot;...</source>
        <translation>Buscando llamadores de &quot;%1&quot;...</translation>
    </message>
    <message>
        <source>Callers of &quot;%1&quot; (%2)</source>
        <translation>Llamadas a &quot;%1&quot; (%2)</translation>
    </message>
    <message>
        <source>&quot;%1&quot; has %2 caller(s)</source>
        <translation>&quot;%1&quot; tiene %2 llamada(s)</translation>
    </message>
    <message>
        <source>The project index is not ready yet. Please try again later.</source>
        <translation>El índice del proyecto aún no está listo. Inténtelo de nuevo más tarde.</translation>
    </message>
    <message>
        <source>Please open a file first</source>
        <translation>Abra primero un archivo</translation>
    </message>
    <message>
        <source>No match for &quot;%1&quot; in the current file</source>
        <translation>No se encontró &quot;%1&quot; en el archivo actual</translation>
    </message>
    <message>
        <source>Please enter search text</source>
        <translation>Introduzca el texto de búsqueda</translation>
    </message>
    <message>
        <source>Search is not supported in hex mode</source>
        <translation>La búsqueda no está disponible en el modo hexadecimal</translation>
    </message>
    <message>
        <source>No files to search</source>
        <translation>No hay archivos que buscar</translation>
    </message>
    <message>
        <source>Searching for &quot;%2&quot; in [%1]...</source>
        <translation>Buscando &quot;%2&quot; en [%1]...</translation>
    </message>
    <message>
        <source>Search &quot;%1&quot; (%2, %3 matches)</source>
        <translation>Buscar &quot;%1&quot; (%2, %3 coincidencias)</translation>
    </message>
    <message>
        <source>&quot;%1&quot; matched %2 time(s)</source>
        <translation>&quot;%1&quot; coincidió %2 vez/veces</translation>
    </message>
    <message>
        <source>Find</source>
        <translation>Buscar</translation>
    </message>
    <message>
        <source>Replace with</source>
        <translation>Reemplazar por</translation>
    </message>
    <message>
        <source>Scope</source>
        <translation>Ámbito</translation>
    </message>
    <message>
        <source>Replace Next</source>
        <translation>Reemplazar siguiente</translation>
    </message>
    <message>
        <source>Replace All</source>
        <translation>Reemplazar todo</translation>
    </message>
    <message>
        <source>Close</source>
        <translation>Cerrar</translation>
    </message>
    <message>
        <source>Open a file in the text editor first</source>
        <translation>Abra primero un archivo en el editor de texto</translation>
    </message>
    <message>
        <source>Please enter text to find</source>
        <translation>Introduzca el texto que desea buscar</translation>
    </message>
    <message>
        <source>&quot;%1&quot; not found</source>
        <translation>No se encontró &quot;%1&quot;</translation>
    </message>
    <message>
        <source>Replaced 1 occurrence</source>
        <translation>Se reemplazó 1 coincidencia</translation>
    </message>
    <message>
        <source>No files to replace in</source>
        <translation>No hay archivos en los que reemplazar</translation>
    </message>
    <message>
        <source>Failed to write file: %1</source>
        <translation>Error al escribir el archivo: %1</translation>
    </message>
    <message>
        <source>No replaceable content found</source>
        <translation>No se encontró contenido que reemplazar</translation>
    </message>
    <message>
        <source>Replace all complete: %1 occurrence(s) in %2 file(s)</source>
        <translation>Reemplazo completo: %1 coincidencias en %2 archivos</translation>
    </message>
    <message>
        <source> (%1 open file(s) can be undone with Ctrl+Z)</source>
        <translation> (%1 archivo(s) abierto(s) se pueden deshacer con Ctrl+Z)</translation>
    </message>
    <message>
        <source>Go to Line</source>
        <translation>Ir a la línea</translation>
    </message>
    <message>
        <source>Line number: </source>
        <translation>Número de línea: </translation>
    </message>
    <message>
        <source>Jumped to line %1</source>
        <translation>Se saltó a la línea %1</translation>
    </message>
    <message>
        <source>Switch Editor</source>
        <translation>Cambiar de editor</translation>
    </message>
    <message>
        <source>“%1” has unsaved changes that will be lost. Save first?</source>
        <translation>«%1» tiene cambios sin guardar que se perderán. ¿Guardar primero?</translation>
    </message>
    <message>
        <source>Image Preview</source>
        <translation>Vista previa de imagen</translation>
    </message>
    <message>
        <source>Hex Editor</source>
        <translation>Editor hexadecimal</translation>
    </message>
    <message>
        <source>Text Editor</source>
        <translation>Editor de texto</translation>
    </message>
    <message>
        <source>Switched to %1: %2</source>
        <translation>Cambiado a %1: %2</translation>
    </message>
    <message>
        <source>The current file is not an HTML page</source>
        <translation>El archivo actual no es una página HTML</translation>
    </message>
    <message>
        <source>Open in Browser</source>
        <translation>Abrir en el navegador</translation>
    </message>
    <message>
        <source>“%1” has unsaved changes; the browser will load the version on disk. Save first?</source>
        <translation>«%1» tiene cambios sin guardar; el navegador leerá la versión del disco. ¿Guardar primero?</translation>
    </message>
    <message>
        <source>No usable browser found; cannot open: %1</source>
        <translation>No se encontró ningún navegador disponible; no se puede abrir: %1</translation>
    </message>
    <message>
        <source>the system default browser</source>
        <translation>el navegador predeterminado del sistema</translation>
    </message>
    <message>
        <source>Opened %2 with %1</source>
        <translation>Se abrió %2 con %1</translation>
    </message>
    <message>
        <source>Fit to Window(F9)</source>
        <translation>Ajustar a la ventana(F9)</translation>
    </message>
    <message>
        <source>Image(F10)</source>
        <translation>Imagen(F10)</translation>
    </message>
    <message>
        <source>TXT(F10)</source>
        <translation>TXT(F10)</translation>
    </message>
    <message>
        <source>Format Code</source>
        <translation>Formatear código</translation>
    </message>
    <message>
        <source>astyle (Artistic Style) was not found.

Please install it and try again, for example:
    sudo apt install astyle

Or download it from https://astyle.sourceforge.net.</source>
        <translation>No se encontró la herramienta de formateo astyle (Artistic Style).

Instálela e inténtelo de nuevo, por ejemplo:
    sudo apt install astyle

O descárguela desde https://astyle.sourceforge.net.</translation>
    </message>
    <message>
        <source>The current file type is not supported by astyle: %1</source>
        <translation>El tipo de archivo actual no es compatible con astyle: %1</translation>
    </message>
    <message>
        <source>“%1” has unsaved changes and must be saved before formatting. Save now?</source>
        <translation>«%1» tiene cambios sin guardar y debe guardarse antes de formatear. ¿Guardar ahora?</translation>
    </message>
    <message>
        <source>Cannot detect the current code style automatically. Enter astyle options manually:</source>
        <translation>No se puede detectar automáticamente el estilo del código. Introduzca los parámetros de astyle manualmente:</translation>
    </message>
    <message>
        <source>Cannot start astyle: %1</source>
        <translation>No se puede iniciar astyle: %1</translation>
    </message>
    <message>
        <source>astyle timed out</source>
        <translation>astyle agotó el tiempo de espera</translation>
    </message>
    <message>
        <source>astyle failed (exit code %1).

%2</source>
        <translation>astyle falló (código de salida %1).

%2</translation>
    </message>
    <message>
        <source>astyle rejected the auto-detected options:
%1

Edit them and retry:</source>
        <translation>astyle rechazó los parámetros detectados automáticamente:
%1

Modifíquelos e inténtelo de nuevo:</translation>
    </message>
    <message>
        <source>Code formatting cancelled</source>
        <translation>Formateo de código cancelado</translation>
    </message>
    <message>
        <source>Cannot read the formatting result: %1</source>
        <translation>No se puede leer el resultado del formateo: %1</translation>
    </message>
    <message>
        <source>Formatted: %1 (%2)</source>
        <translation>Formateado: %1 (%2)</translation>
    </message>
    <message>
        <source>(No records)</source>
        <translation>(Sin registros)</translation>
    </message>
    <message>
        <source>More...</source>
        <translation>Más...</translation>
    </message>
    <message>
        <source>Directory does not exist: </source>
        <translation>El directorio no existe: </translation>
    </message>
    <message>
        <source>No recent directories</source>
        <translation>No hay directorios recientes</translation>
    </message>
    <message>
        <source>First Opened</source>
        <translation>Primera apertura</translation>
    </message>
    <message>
        <source>Last Opened</source>
        <translation>Última apertura</translation>
    </message>
    <message>
        <source>Save</source>
        <translation>Guardar</translation>
    </message>
    <message>
        <source>Don&apos;t Save</source>
        <translation>No guardar</translation>
    </message>
    <message>
        <source>File not found: %1</source>
        <translation>El archivo no existe: %1</translation>
    </message>
    <message>
        <source>Opened with the system default application: %1</source>
        <translation>Abierto con la aplicación predeterminada del sistema: %1</translation>
    </message>
    <message>
        <source>No application is associated with this file type: %1</source>
        <translation>No hay ninguna aplicación asociada a este tipo de archivo: %1</translation>
    </message>
    <message>
        <source>Open File</source>
        <translation>Abrir archivo</translation>
    </message>
    <message>
        <source>Cannot Preview Image</source>
        <translation>No se puede previsualizar la imagen</translation>
    </message>
    <message>
        <source>Cannot preview image &quot;%1&quot;.</source>
        <translation>No se puede previsualizar la imagen «%1».</translation>
    </message>
    <message>
        <source>The file may be corrupted, or this format is not supported in this version.</source>
        <translation>Es posible que el archivo esté dañado o que este formato no sea compatible con esta versión.</translation>
    </message>
    <message>
        <source>Reason: %1</source>
        <translation>Motivo: %1</translation>
    </message>
    <message>
        <source>View as Hex</source>
        <translation>Ver en hexadecimal</translation>
    </message>
    <message>
        <source> ●</source>
        <translation> ●</translation>
    </message>
    <message>
        <source>Unsaved Changes</source>
        <translation>Cambios sin guardar</translation>
    </message>
    <message>
        <source>“%1” has unsaved changes. Save now?</source>
        <translation>«%1» tiene cambios sin guardar. ¿Guardar ahora?</translation>
    </message>
    <message>
        <source>Close Others</source>
        <translation>Cerrar las demás</translation>
    </message>
    <message>
        <source>Close All to the Right</source>
        <translation>Cerrar todas a la derecha</translation>
    </message>
    <message>
        <source>Close All</source>
        <translation>Cerrar todas</translation>
    </message>
    <message>
        <source>Stopping indexing...</source>
        <translation>Deteniendo la indexación...</translation>
    </message>
    <message>
        <source>An AI session is running</source>
        <translation>Hay una sesión de IA en curso</translation>
    </message>
    <message>
        <source>The AI is still handling the current request; quitting now interrupts this session.

Quit anyway?</source>
        <translation>La IA todavía está procesando la solicitud actual; salir ahora interrumpirá esta sesión.

¿Salir de todos modos?</translation>
    </message>
    <message>
        <source>Keep waiting</source>
        <translation>Seguir esperando</translation>
    </message>
    <message>
        <source>Repeated targets %1 times (%2 KB)</source>
        <translation>Objetivos repetidos %1 veces (%2 KB)</translation>
    </message>
    <message>
        <source> (round %1 dropped %2 percentage points)</source>
        <translation>(la ronda %1 cayó %2 puntos porcentuales)</translation>
    </message>
    <message>
        <source> (round %1 dropped %2 percentage points, matching the history compaction recorded for that round)</source>
        <translation>(la ronda %1 cayó %2 puntos porcentuales, en línea con la compactación del historial registrada en esa ronda)</translation>
    </message>
    <message>
        <source> (round %1 dropped %2 percentage points: that round has a history compaction record, but the prefix cache was mostly preserved, so the drop comes mainly from new content)</source>
        <translation>(la ronda %1 cayó %2 puntos porcentuales: esa ronda tiene un registro de compactación del historial, pero la caché de prefijo se conservó en gran parte, por lo que la caída se debe sobre todo al contenido nuevo)</translation>
    </message>
    <message>
        <source> (round %1 dropped %2 percentage points: input grew from %3 to %4 tokens; new content diluted the hit rate, with no history compaction)</source>
        <translation>(la ronda %1 cayó %2 puntos porcentuales: la entrada creció de %3 a %4 tokens; el contenido nuevo diluyó la tasa de acierto y no hubo compactación del historial)</translation>
    </message>
    <message>
        <source> (round %1 dropped %2 percentage points: the cached prefix shrank without a history compaction record for that round; aged tool results or other prefix rewrites may be responsible)</source>
        <translation>(la ronda %1 cayó %2 puntos porcentuales: el prefijo en caché se acortó sin un registro de compactación del historial en esa ronda; puede deberse al envejecimiento de resultados de herramientas u otras reescrituras del prefijo)</translation>
    </message>
</context>
<context>
    <name>OpenAiCompatProvider</name>
    <message>
        <source>The reply was truncated at the length limit and may be incomplete</source>
        <translation>La respuesta se truncó al alcanzar el límite de longitud y puede estar incompleta</translation>
    </message>
    <message>
        <source>Response too large (over %1 MB), aborted</source>
        <translation>Respuesta demasiado grande (más de %1 MB), abortada</translation>
    </message>
    <message>
        <source>The cumulative active-time limit was reached; this answer was wrapped up and staged edits were not committed.</source>
        <translation>Se alcanzó el límite acumulado de tiempo activo; esta respuesta se cerró y los cambios preparados no se confirmaron.</translation>
    </message>
    <message>
        <source>The previous request is still running</source>
        <translation>La solicitud anterior aún está en curso</translation>
    </message>
    <message>
        <source>No endpoint URL configured; set one in AI Settings</source>
        <translation>No se ha configurado la dirección del endpoint; configúrala en Configuración de IA</translation>
    </message>
    <message>
        <source>No project to resume</source>
        <translation>No hay ningún proyecto que reanudar</translation>
    </message>
    <message>
        <source>This run already finished normally; no resume is needed</source>
        <translation>Esta ejecución ya terminó correctamente; no hace falta reanudarla</translation>
    </message>
    <message>
        <source>This run has no resumable history</source>
        <translation>Esta ejecución no tiene historial reanudable</translation>
    </message>
    <message>
        <source>The staging base changed while suspended for these files, so their staged edits were discarded: %1</source>
        <translation>La base de preparación de estos archivos cambió mientras estaba suspendida, así que se descartaron sus cambios preparados: %1</translation>
    </message>
    <message>
        <source>Failed to resume the run</source>
        <translation>Error al reanudar la ejecución</translation>
    </message>
    <message>
        <source>Preparing the workspace checkpoint…</source>
        <translation>Preparando el punto de control del espacio de trabajo…</translation>
    </message>
    <message>
        <source>Resume run</source>
        <translation>Reanudar ejecución</translation>
    </message>
    <message>
        <source>AI request</source>
        <translation>Solicitud de IA</translation>
    </message>
    <message>
        <source>Before AI request: %1</source>
        <translation>Antes de la solicitud de IA: %1</translation>
    </message>
    <message>
        <source>Failed to create the workspace checkpoint: %1</source>
        <translation>No se pudo crear el punto de control del espacio de trabajo: %1</translation>
    </message>
    <message>
        <source>Request too large (%1 MB, limit %2 MB); please attach fewer files or less selected text</source>
        <translation>Solicitud demasiado grande (%1 MB, límite %2 MB); adjunte menos archivos o menos texto seleccionado</translation>
    </message>
    <message>
        <source>Request content is too large (limit %1 MB); reduce attached files or the selection</source>
        <translation>El contenido de la solicitud es demasiado grande (límite %1 MB); reduzca los archivos adjuntos o la selección</translation>
    </message>
    <message>
        <source>The model wrote a tool call as plain text, so no tools were run this turn. To let the AI read files or query the index, enable &quot;Allow AI to use project tools&quot; in AI settings and retry; if this keeps happening, switch to another model.</source>
        <translation>El modelo escribió la llamada a herramienta como texto plano y no se ejecutó ninguna herramienta en este turno. Para que la IA lea archivos o consulte el índice, active «Permitir que la IA use herramientas del proyecto» en los ajustes de IA y vuelva a intentarlo; si se repite, cambie de modelo.</translation>
    </message>
    <message>
        <source>The answer was truncated at the length limit and its whole-file rewrite suggestions were discarded; retry, or ask the model to edit in chunks with apply_patch</source>
        <translation>La respuesta se truncó por el límite de longitud y se descartaron sus sugerencias de reescritura completa; vuelva a intentarlo o pida al modelo que edite por bloques con apply_patch</translation>
    </message>
</context>
<context>
    <name>PatchApplier</name>
    <message>
        <source>Restore staged patch: the entry is not an object</source>
        <translation>Restaurar parche preparado: la entrada no es un objeto</translation>
    </message>
    <message>
        <source>Restore staged patch: invalid path %1</source>
        <translation>Restaurar parche preparado: ruta no válida %1</translation>
    </message>
    <message>
        <source>The model output was truncated at the length limit; the unconfirmed changes staged in this turn were discarded</source>
        <translation>La salida del modelo se truncó por el límite de longitud; se descartaron los cambios preparados y no confirmados de este turno</translation>
    </message>
    <message>
        <source>The following files have unsaved changes in the editor and were not committed: %1. Save or discard the changes and retry.</source>
        <translation>Los siguientes archivos tienen cambios sin guardar en el editor y no se han confirmado: %1. Guarde o descarte los cambios y vuelva a intentarlo.</translation>
    </message>
    <message>
        <source>%1 (%2 → %3 lines)</source>
        <translation>%1 (%2 → %3 líneas)</translation>
    </message>
    <message>
        <source>%1 (new, %2 lines)</source>
        <translation>%1 (nuevo, %2 líneas)</translation>
    </message>
    <message>
        <source>%1 (deleted, %2 lines)</source>
        <translation>%1 (eliminado, %2 líneas)</translation>
    </message>
</context>
<context>
    <name>QObject</name>
    <message>
        <source>Permanent</source>
        <translation>Permanente</translation>
    </message>
    <message>
        <source>This run</source>
        <translation>Esta ejecución</translation>
    </message>
    <message>
        <source>Allowed per subcommand</source>
        <translation>Permitido por subcomando</translation>
    </message>
    <message>
        <source>Exact command</source>
        <translation>Comando exacto</translation>
    </message>
    <message>
        <source>Cannot write file: %1 (%2)</source>
        <translation>No se puede escribir el archivo: %1 (%2)</translation>
    </message>
    <message>
        <source>Failed to write file: %1</source>
        <translation>Error al escribir el archivo: %1</translation>
    </message>
    <message>
        <source>Cannot set the permissions of the configuration file: %1</source>
        <translation>No se pueden establecer los permisos del archivo de configuración: %1</translation>
    </message>
    <message>
        <source>Unknown</source>
        <translation>Desconocido</translation>
    </message>
    <message>
        <source>%1 to %2</source>
        <translation>%1 a %2</translation>
    </message>
</context>
<context>
    <name>RunStore</name>
    <message>
        <source>run store: another process is writing the run record</source>
        <translation>run store: otro proceso está escribiendo el registro de ejecución</translation>
    </message>
    <message>
        <source>run store: cannot create %1</source>
        <translation>run store: no se puede crear %1</translation>
    </message>
    <message>
        <source>run store: missing project root or invalid run_id</source>
        <translation>run store: falta la raíz del proyecto o el run_id no es válido</translation>
    </message>
    <message>
        <source>run store: cannot write %1</source>
        <translation>run store: no se puede escribir %1</translation>
    </message>
    <message>
        <source>run store: commit failed %1</source>
        <translation>run store: falló la confirmación %1</translation>
    </message>
    <message>
        <source>run store: the record is empty</source>
        <translation>run store: el registro está vacío</translation>
    </message>
    <message>
        <source>run store: cannot read %1</source>
        <translation>run store: no se puede leer %1</translation>
    </message>
    <message>
        <source>run store: JSON parse failed %1</source>
        <translation>run store: falló el análisis del JSON %1</translation>
    </message>
    <message>
        <source>run store: snapshot schema %1 is newer than the supported %2</source>
        <translation>run store: el esquema de la instantánea %1 es más reciente que el admitido %2</translation>
    </message>
    <message>
        <source>run store: the records list is empty</source>
        <translation>run store: la lista de registros está vacía</translation>
    </message>
    <message>
        <source>run store: invalid run_id</source>
        <translation>run store: run_id no válido</translation>
    </message>
    <message>
        <source>run store: cannot remove %1</source>
        <translation>run store: no se puede eliminar %1</translation>
    </message>
</context>
<context>
    <name>TaskStore</name>
    <message>
        <source>task store: missing project root or invalid task_id</source>
        <translation>task store: falta la raíz del proyecto o el task_id no es válido</translation>
    </message>
    <message>
        <source>task store: cannot create %1</source>
        <translation>task store: no se puede crear %1</translation>
    </message>
    <message>
        <source>task store: cannot write %1</source>
        <translation>task store: no se puede escribir %1</translation>
    </message>
    <message>
        <source>task store: commit failed %1</source>
        <translation>task store: falló la confirmación %1</translation>
    </message>
    <message>
        <source>task store: the record is empty</source>
        <translation>task store: el registro está vacío</translation>
    </message>
    <message>
        <source>task store: cannot read %1</source>
        <translation>task store: no se puede leer %1</translation>
    </message>
    <message>
        <source>task store: JSON parse failed %1</source>
        <translation>task store: falló el análisis del JSON %1</translation>
    </message>
    <message>
        <source>task store: record schema %1 is newer than the supported %2</source>
        <translation>task store: el esquema del registro %1 es más reciente que el admitido %2</translation>
    </message>
</context>
<context>
    <name>TlsPinChangeDialog</name>
    <message>
        <source>TLS certificate fingerprint changed</source>
        <translation>La huella del certificado TLS ha cambiado</translation>
    </message>
    <message>
        <source>The certificate presented in the TLS handshake with %1 does not match the saved pin.
The request was aborted before the API key and source code were sent, so the server never received this request body.</source>
        <translation>El certificado presentado en el handshake TLS con %1 no coincide con el valor fijado guardado.
La solicitud se abortó antes de enviar la clave de API y el código fuente, así que el servidor no recibió el cuerpo de esta solicitud.</translation>
    </message>
    <message>
        <source>Assessment: issuer and subject are unchanged, so this may be a normal server renewal.
A fingerprint change alone does not prove safety, though; update only if you trust the current network.</source>
        <translation>Valoración: el emisor y el sujeto no han cambiado, así que puede ser una renovación normal del servidor.
No obstante, un cambio de huella no demuestra por sí solo que sea seguro; actualice solo si confía en la red actual.</translation>
    </message>
    <message>
        <source>Assessment: issuer or subject changed, which is a higher risk.
A server certificate change or a CDN node switch can cause this, but it may also mean the certificate is being replaced by an intermediate gateway. Confirm that the current network is trustworthy, and verify it through an out-of-band channel if necessary.</source>
        <translation>Valoración: el emisor o el sujeto han cambiado, lo que implica un riesgo mayor.
Un cambio de certificado del servidor o un cambio de nodo CDN pueden causarlo, pero también puede significar que una puerta intermedia sustituye el certificado. Confirme que la red actual es de confianza y, si es necesario, verifíquelo por un canal externo.</translation>
    </message>
    <message>
        <source>Assessment: the old record has no certificate details (the fingerprint was saved before the upgrade), so a normal renewal cannot be ruled in or out.
Treat it as high risk: verify it through an out-of-band channel before deciding whether to update.</source>
        <translation>Valoración: el registro antiguo no incluye datos del certificado (la huella se guardó antes de la actualización), así que no se puede determinar si es una renovación normal.
Trátelo como riesgo alto: verifíquelo por un canal externo antes de decidir si actualizar.</translation>
    </message>
    <message>
        <source>Full SHA-256 fingerprint; select it to copy</source>
        <translation>Huella SHA-256 completa; selecciónela para copiarla</translation>
    </message>
    <message>
        <source>(not recorded)</source>
        <translation>(sin registrar)</translation>
    </message>
    <message>
        <source>Host</source>
        <translation>Host</translation>
    </message>
    <message>
        <source>Saved fingerprint</source>
        <translation>Huella guardada</translation>
    </message>
    <message>
        <source>Backup fingerprints</source>
        <translation>Huellas de respaldo</translation>
    </message>
    <message>
        <source>%1 entries:
%2</source>
        <translation>%1 entradas:
%2</translation>
    </message>
    <message>
        <source>Current fingerprint</source>
        <translation>Huella actual</translation>
    </message>
    <message>
        <source>(could not read the certificate)</source>
        <translation>(no se pudo leer el certificado)</translation>
    </message>
    <message>
        <source>Saved issuer</source>
        <translation>Emisor guardado</translation>
    </message>
    <message>
        <source>Current issuer</source>
        <translation>Emisor actual</translation>
    </message>
    <message>
        <source>Saved subject</source>
        <translation>Sujeto guardado</translation>
    </message>
    <message>
        <source>Current subject</source>
        <translation>Sujeto actual</translation>
    </message>
    <message>
        <source>Saved validity</source>
        <translation>Validez guardada</translation>
    </message>
    <message>
        <source>Current validity</source>
        <translation>Validez actual</translation>
    </message>
    <message>
        <source>Updating only changes the fingerprint saved on this machine (the old one is kept as a backup); the aborted request is retried automatically.</source>
        <translation>Actualizar solo cambia la huella guardada en este equipo (la anterior se conserva como respaldo); la solicitud abortada se reintenta automáticamente.</translation>
    </message>
    <message>
        <source>I confirm this is a normal server renewal and I trust the current network</source>
        <translation>Confirmo que es una renovación normal del servidor y que confío en la red actual</translation>
    </message>
    <message>
        <source>I have verified this certificate change (for example a server certificate change or a CDN switch) and want to update the pin</source>
        <translation>He verificado este cambio de certificado (por ejemplo, un cambio de certificado del servidor o de CDN) y confirmo la actualización del valor fijado</translation>
    </message>
    <message>
        <source>Abort only, do not update</source>
        <translation>Solo abortar, sin actualizar</translation>
    </message>
    <message>
        <source>Update fingerprint</source>
        <translation>Actualizar huella</translation>
    </message>
</context>
<context>
    <name>TlsPolicy</name>
    <message>
        <source>Invalid endpoint URL: it must include a host name, for example https://api.example.com/v1</source>
        <translation>Dirección de API no válida: debe incluir un nombre de host, por ejemplo https://api.example.com/v1</translation>
    </message>
    <message>
        <source>The endpoint URL must not contain a user name or password; put the credentials in the API key field.</source>
        <translation>La dirección de API no puede contener un nombre de usuario ni una contraseña; introduzca las credenciales en el campo de clave de API.</translation>
    </message>
    <message>
        <source>Only https is allowed: this address uses plain http, so the API key, your prompts and source code can be read directly by a gateway or onlooker on the same network. Loopback addresses (127.0.0.1/::1/localhost) may still use http.</source>
        <translation>Solo se permite https: esta dirección usa http sin cifrar, por lo que la clave de API, sus preguntas y el código fuente pueden ser leídos directamente por una puerta de enlace o por cualquiera en la misma red. Las direcciones de bucle local (127.0.0.1/::1/localhost) sí pueden usar http.</translation>
    </message>
    <message>
        <source>The endpoint URL is missing the https:// prefix.</source>
        <translation>A la dirección de API le falta el prefijo https://.</translation>
    </message>
    <message>
        <source>Only https is supported; loopback addresses may also use http.</source>
        <translation>Solo se admite https; las direcciones de bucle local también pueden usar http.</translation>
    </message>
    <message>
        <source>Unknown</source>
        <translation>Desconocido</translation>
    </message>
    <message>
        <source>%1 to %2</source>
        <translation>%1 a %2</translation>
    </message>
    <message>
        <source>The server certificate public key could not be read, so this request was rejected.</source>
        <translation>No se pudo leer la clave pública del certificado del servidor, por lo que se rechazó esta solicitud.</translation>
    </message>
    <message>
        <source>The server certificate public-key fingerprint does not match the stored one (host %1). The server may have changed its certificate or switched CDN nodes, or an intermediary gateway may have replaced the certificate. The request was not sent; if you confirm that the server really changed its certificate, you can update the fingerprint in the AI model settings.</source>
        <translation>La huella de la clave pública del certificado del servidor no coincide con la guardada (host %1). Puede que el servidor haya cambiado el certificado o de nodo de CDN, o que una puerta de enlace intermedia lo haya sustituido. La solicitud no se envió; si confirma que el servidor cambió realmente el certificado, puede actualizar la huella en la configuración del modelo de IA.</translation>
    </message>
</context>
<context>
    <name>TlsTrustDialog</name>
    <message>
        <source>First connection: confirm and record the certificate</source>
        <translation>Primera conexión: confirmar y registrar el certificado</translation>
    </message>
    <message>
        <source>Connecting to %1.

The host name matches and system CA validation passed. This time the public key fingerprint of the server certificate will be recorded, so later connections can be checked for replacement.</source>
        <translation>Conectando con %1.

El nombre del host coincide y la validación con las CA del sistema ha pasado. En esta conexión se registrará la huella de clave pública del certificado del servidor, para detectar más adelante si la conexión se sustituye.</translation>
    </message>
    <message>
        <source>Host</source>
        <translation>Host</translation>
    </message>
    <message>
        <source>Issuer</source>
        <translation>Emisor</translation>
    </message>
    <message>
        <source>Valid</source>
        <translation>Validez</translation>
    </message>
    <message>
        <source>(no certificate obtained)</source>
        <translation>(no se obtuvo el certificado)</translation>
    </message>
    <message>
        <source>Copy fingerprint</source>
        <translation>Copiar huella</translation>
    </message>
    <message>
        <source>Public key fingerprint (SHA-256)</source>
        <translation>Huella de clave pública (SHA-256)</translation>
    </message>
    <message>
        <source>On the first connection a fingerprint cannot reveal a man-in-the-middle: it only proves identity when compared with a value obtained through an out-of-band channel.

If you are on a public network, check whether the &quot;Issuer&quot; above is the gateway&apos;s TLS inspection proxy; if you cannot tell, cancel and connect from a trusted network instead. You do not need to judge whether the fingerprint itself is &quot;safe&quot;; it is recorded so that later connections can be checked for changes.</source>
        <translation>En la primera conexión, una huella no permite detectar a un intermediario: solo demuestra identidad cuando se compara con un valor obtenido por un canal externo.

Si está en una red pública, compruebe si el «Emisor» de arriba es el proxy de inspección TLS de la puerta de enlace; si no puede determinarlo, cancele y conéctese desde una red de confianza. No hace falta que juzgue si la huella en sí es «segura»; se registra para poder detectar cambios en conexiones posteriores.</translation>
    </message>
    <message>
        <source>Continue and record</source>
        <translation>Continuar y registrar</translation>
    </message>
    <message>
        <source>Cancel</source>
        <translation>Cancelar</translation>
    </message>
    <message>
        <source>Copied</source>
        <translation>Copiado</translation>
    </message>
</context>
<context>
    <name>TraceExport</name>
    <message>
        <source>(unknown)</source>
        <translation>(desconocido)</translation>
    </message>
    <message>
        <source># Session trace

(no messages)
</source>
        <translation># Traza de la sesión

(sin mensajes)
</translation>
    </message>
    <message>
        <source>(untitled)</source>
        <translation>(sin título)</translation>
    </message>
    <message>
        <source># Session trace: %1</source>
        <translation># Traza de la sesión: %1</translation>
    </message>
    <message>
        <source>- Session ID: %1</source>
        <translation>- ID de sesión: %1</translation>
    </message>
    <message>
        <source>- Created: %1</source>
        <translation>- Creada: %1</translation>
    </message>
    <message>
        <source>- Updated: %1</source>
        <translation>- Actualizada: %1</translation>
    </message>
    <message>
        <source>- Messages: %1</source>
        <translation>- Mensajes: %1</translation>
    </message>
    <message>
        <source>- Tool calls: %1</source>
        <translation>- Llamadas a herramientas: %1</translation>
    </message>
    <message>
        <source>- Failed: %1</source>
        <translation>- Fallidas: %1</translation>
    </message>
    <message>
        <source>- Cache hits: %1</source>
        <translation>- Aciertos de caché: %1</translation>
    </message>
    <message>
        <source>## Usage</source>
        <translation>## Uso</translation>
    </message>
    <message>
        <source>Unknown</source>
        <translation>Desconocido</translation>
    </message>
    <message>
        <source>- Cost: %1</source>
        <translation>- Coste: %1</translation>
    </message>
    <message>
        <source>## Tool statistics (top 10 by total time)</source>
        <translation>## Estadísticas de herramientas (top 10 por tiempo total)</translation>
    </message>
    <message>
        <source>(no tool calls)</source>
        <translation>(sin llamadas a herramientas)</translation>
    </message>
    <message>
        <source>| Name | Count | Failed | Cache | Total | Max | Median |</source>
        <translation>| Nombre | Veces | Fallos | Caché | Total | Máx. | Mediana |</translation>
    </message>
    <message>
        <source>## Per round</source>
        <translation>## Por ronda</translation>
    </message>
    <message>
        <source>| Round | Tools | Failed | Elapsed |</source>
        <translation>| Ronda | Herramientas | Fallos | Duración |</translation>
    </message>
    <message>
        <source>| Round %1 | %2 | %3 | %4 ms |</source>
        <translation>| Ronda %1 | %2 | %3 | %4 ms |</translation>
    </message>
    <message>
        <source>## Trace details</source>
        <translation>## Detalle de la traza</translation>
    </message>
    <message>
        <source>Failed</source>
        <translation>Fallida</translation>
    </message>
    <message>
        <source>Cache</source>
        <translation>Caché</translation>
    </message>
    <message>
        <source>OK</source>
        <translation>Correcta</translation>
    </message>
    <message>
        <source>- [%1] round %2 %3 (%4, %5ms) args: %6 result: %7</source>
        <translation>- [%1] ronda %2 %3 (%4, %5ms) args: %6 resultado: %7</translation>
    </message>
</context>
<context>
    <name>WorkspaceCheckpoint</name>
    <message>
        <source>%1: cannot start git</source>
        <translation>%1: no se puede iniciar git</translation>
    </message>
    <message>
        <source>%1: git timed out and was terminated</source>
        <translation>%1: git agotó el tiempo de espera y se terminó</translation>
    </message>
    <message>
        <source>%1: git exited with code %2</source>
        <translation>%1: git terminó con el código %2</translation>
    </message>
    <message>
        <source>git rev-parse --git-dir failed</source>
        <translation>git rev-parse --git-dir falló</translation>
    </message>
    <message>
        <source>git rev-parse --git-dir returned no output</source>
        <translation>git rev-parse --git-dir no devolvió ninguna salida</translation>
    </message>
    <message>
        <source>git add failed</source>
        <translation>git add falló</translation>
    </message>
    <message>
        <source>git write-tree failed</source>
        <translation>git write-tree falló</translation>
    </message>
    <message>
        <source>Cannot generate a unique checkpoint id</source>
        <translation>No se puede generar un id de punto de control único</translation>
    </message>
    <message>
        <source>git commit-tree failed</source>
        <translation>git commit-tree falló</translation>
    </message>
    <message>
        <source>git update-ref failed</source>
        <translation>git update-ref falló</translation>
    </message>
    <message>
        <source>Checkpoint not found: %1</source>
        <translation>Punto de control no encontrado: %1</translation>
    </message>
    <message>
        <source>git ls-tree failed</source>
        <translation>git ls-tree falló</translation>
    </message>
    <message>
        <source>git ls-files failed</source>
        <translation>git ls-files falló</translation>
    </message>
    <message>
        <source>git checkout failed</source>
        <translation>git checkout falló</translation>
    </message>
    <message>
        <source>git clean failed</source>
        <translation>git clean falló</translation>
    </message>
    <message>
        <source>These files could not be deleted: %1</source>
        <translation>No se pudieron eliminar estos archivos: %1</translation>
    </message>
    <message>
        <source>git for-each-ref failed</source>
        <translation>git for-each-ref falló</translation>
    </message>
    <message>
        <source>Cannot create the object directory: %1</source>
        <translation>No se puede crear el directorio de objetos: %1</translation>
    </message>
    <message>
        <source>Cannot write the object: %1</source>
        <translation>No se puede escribir el objeto: %1</translation>
    </message>
    <message>
        <source>The project has more than %1 files, so no whole-round directory checkpoint was created; AI file changes can still be rolled back file by file in &quot;Edit history&quot;. Consider using a git repository for whole-round rollback</source>
        <translation>El proyecto tiene más de %1 archivos, por lo que no se creó un punto de control de directorio de toda la ronda; los cambios de la IA en archivos aún pueden revertirse archivo por archivo en «Historial de cambios». Considere usar un repositorio git para revertir toda la ronda</translation>
    </message>
    <message>
        <source>The workspace exceeds 2GB, so no whole-round directory checkpoint was created; AI file changes can still be rolled back file by file in &quot;Edit history&quot;. Consider shrinking the workspace or using a git repository</source>
        <translation>El espacio de trabajo supera los 2GB, por lo que no se creó un punto de control de directorio de toda la ronda; los cambios de la IA en archivos aún pueden revertirse archivo por archivo en «Historial de cambios». Considere reducir el espacio de trabajo o usar un repositorio git</translation>
    </message>
    <message>
        <source>Checkpoint manifest is corrupt: %1</source>
        <translation>El manifiesto del punto de control está dañado: %1</translation>
    </message>
    <message>
        <source>Cannot create the checkpoint directory: %1</source>
        <translation>No se puede crear el directorio del punto de control: %1</translation>
    </message>
    <message>
        <source>Failed to write the checkpoint manifest: %1</source>
        <translation>No se pudo escribir el manifiesto del punto de control: %1</translation>
    </message>
    <message>
        <source>Cannot write to the checkpoint directory: %1</source>
        <translation>No se puede escribir en el directorio del punto de control: %1</translation>
    </message>
    <message>
        <source>These files could not be restored: %1</source>
        <translation>No se pudieron restaurar estos archivos: %1</translation>
    </message>
    <message>
        <source>The project directory is not available: %1</source>
        <translation>El directorio del proyecto no está disponible: %1</translation>
    </message>
    <message>
        <source>Invalid checkpoint id: %1</source>
        <translation>Id de punto de control no válido: %1</translation>
    </message>
</context>
</TS>
