<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE TS>
<TS version="2.1" language="pt_BR">
<context>
    <name>AgentLoop</name>
    <message>
        <source>

(Answer truncated because the model&apos;s length limit was reached)</source>
        <translation>

(Resposta truncada porque o limite de comprimento do modelo foi atingido)</translation>
    </message>
    <message>
        <source>

(Answer interrupted by the content safety policy)</source>
        <translation>

(Resposta interrompida pela política de segurança de conteúdo)</translation>
    </message>
    <message>
        <source>Continue the unfinished task: verify current progress and existing evidence first, then keep going; do not redo completed work.</source>
        <translation>Continue a tarefa pendente: verifique primeiro o progresso atual e as evidências existentes, depois prossiga; não repita o trabalho já concluído.</translation>
    </message>
    <message>
        <source>Canceled: the certificate fingerprint of the first connection was not trusted, so the request was not sent.</source>
        <translation>Cancelado: a impressão digital do certificado da primeira conexão não foi confiável, portanto a solicitação não foi enviada.</translation>
    </message>
    <message>
        <source>Aborted: the certificate fingerprint was not updated, so this request was not sent.</source>
        <translation>Abortado: a impressão digital do certificado não foi atualizada, portanto esta solicitação não foi enviada.</translation>
    </message>
    <message>
        <source>This answer has been running for %1 hours (including time spent waiting for confirmation); wrapping up with the results so far</source>
        <translation>Esta resposta está em andamento há %1 horas (incluindo o tempo de espera por confirmações); finalizando com os resultados obtidos até agora</translation>
    </message>
    <message>
        <source>The daily active-time limit has been reached (%1 minutes)</source>
        <translation>O limite diário de tempo ativo foi atingido (%1 minutos)</translation>
    </message>
    <message>
        <source>The daily tool-call round limit has been reached (%1 rounds)</source>
        <translation>O limite diário de rodadas de chamadas de ferramentas foi atingido (%1 rodadas)</translation>
    </message>
    <message>
        <source>Insufficient daily input-token budget (used %1 / %2; estimated %3 this round)</source>
        <translation>Orçamento diário de tokens de entrada insuficiente (usado %1 / %2; estimado %3 nesta rodada)</translation>
    </message>
    <message>
        <source>Over 90% of the daily input-token budget is used; asking the model to converge</source>
        <translation>Mais de 90% do orçamento diário de tokens de entrada foi usado; solicitando que o modelo convirja</translation>
    </message>
    <message>
        <source>The tool call round limit has been reached (%1 rounds)</source>
        <translation>O limite de rodadas de chamadas de ferramenta foi atingido (%1 rodadas)</translation>
    </message>
    <message>
        <source>This answer has used up its input token budget (%1)</source>
        <translation>Esta resposta esgotou o orçamento de tokens de entrada (%1)</translation>
    </message>
    <message>
        <source>Tool call rounds are close to the limit; asking the model to converge and conclude</source>
        <translation>As rodadas de chamadas de ferramenta estão próximas do limite; pedindo ao modelo que converja e conclua</translation>
    </message>
    <message>
        <source>Used %1 tool-call rounds; prompting the model to assess whether it can answer now</source>
        <translation>Foram usadas %1 rodadas de chamadas de ferramentas; solicitando ao modelo que avalie se já pode responder</translation>
    </message>
    <message>
        <source>This answer has used %1% of the input budget; prompting the model to converge</source>
        <translation>Esta resposta usou %1% do orçamento de entrada; solicitando que o modelo convirja</translation>
    </message>
    <message>
        <source>The call budget has been reached; waiting for confirmation to continue</source>
        <translation>O orçamento de chamadas foi atingido; aguardando confirmação para continuar</translation>
    </message>
    <message>
        <source>Budget extended (+%1 rounds); continuing</source>
        <translation>Orçamento estendido (+%1 rodadas); continuando</translation>
    </message>
    <message>
        <source>The budget limit (%1) was reached and no closing summary could be generated.</source>
        <translation>O limite de orçamento (%1) foi atingido e não foi possível gerar um resumo de encerramento.</translation>
    </message>
    <message>
        <source>

&gt; Run budget reached (%1). The following is the automatic wrap-up note.

</source>
        <translation>

&gt; Orçamento de execução atingido (%1). A seguir, a nota de encerramento automático.

</translation>
    </message>
    <message>
        <source>Run budget reached; generating a wrap-up answer…</source>
        <translation>Orçamento de execução atingido; gerando uma resposta de encerramento…</translation>
    </message>
    <message>
        <source>The context exceeded the model window; trimmed the earliest content and retried</source>
        <translation>O contexto excedeu a janela do modelo; o conteúdo mais antigo foi removido e a tentativa foi refeita</translation>
    </message>
    <message>
        <source>%1 (retried %2 times)</source>
        <translation>%1 (tentado novamente %2 vezes)</translation>
    </message>
    <message>
        <source>Request failed (%1), retrying in %2 s (%3/%4)</source>
        <translation>Solicitação falhou (%1), tentando novamente em %2 s (%3/%4)</translation>
    </message>
    <message>
        <source>The context still exceeds the model window: attach fewer files or less selected text, or set &quot;Context window&quot; in the model settings to the real window size</source>
        <translation>O contexto ainda excede a janela do modelo: anexe menos arquivos ou menos texto selecionado, ou defina &quot;Janela de contexto&quot; nas configurações do modelo para o tamanho real da janela</translation>
    </message>
    <message>
        <source>The API returned an unknown error</source>
        <translation>A API retornou um erro desconhecido</translation>
    </message>
    <message>
        <source>The model output fell into a repetition loop and this round was aborted (retry or switch to another model)</source>
        <translation>A saída do modelo entrou em um loop de repetição e esta rodada foi abortada (tente novamente ou mude de modelo)</translation>
    </message>
    <message>
        <source>Tool call arguments are too large (%1, over %2 KB); aborted</source>
        <translation>Os argumentos da chamada de ferramenta são muito grandes (%1, mais de %2 KB); abortado</translation>
    </message>
    <message>
        <source>Unknown tool</source>
        <translation>Ferramenta desconhecida</translation>
    </message>
    <message>
        <source>The connection was interrupted before the answer was complete</source>
        <translation>A conexão foi interrompida antes de a resposta ser concluída</translation>
    </message>
    <message>
        <source>The response contains no usable content</source>
        <translation>A resposta não contém conteúdo utilizável</translation>
    </message>
    <message>
        <source>Tool calls still arrived during the wrap-up phase; ignored</source>
        <translation>Ainda chegaram chamadas de ferramenta durante a fase de encerramento; ignoradas</translation>
    </message>
    <message>
        <source>Model output was truncated; tool arguments may be incomplete</source>
        <translation>A saída do modelo foi truncada; os argumentos da ferramenta podem estar incompletos</translation>
    </message>
    <message>
        <source>The output was truncated at the length limit; the incomplete file rewrite was discarded and the model is being asked to retry with patches</source>
        <translation>A saída foi truncada no limite de comprimento; a reescrita incompleta do arquivo foi descartada e o modelo está sendo solicitado a tentar novamente com patches</translation>
    </message>
    <message>
        <source>The model output was truncated at the length limit and the incomplete file rewrite was discarded. Split the changes into smaller ones, or switch to a model with a higher output limit.</source>
        <translation>A saída do modelo foi truncada no limite de comprimento e a reescrita incompleta do arquivo foi descartada. Divida as alterações em partes menores ou mude para um modelo com limite de saída maior.</translation>
    </message>
    <message>
        <source>Blocked the whole-file rewrite of %1; asking the model to use apply_patch instead</source>
        <translation>A reescrita completa de %1 foi bloqueada; pedindo ao modelo que use apply_patch</translation>
    </message>
    <message>
        <source>The model insisted on rewriting the large file %1 in full, so it was discarded. Ask it to edit in chunks with apply_patch.</source>
        <translation>O modelo insistiu em reescrever completamente o arquivo grande %1, por isso foi descartado. Peça que edite em partes com apply_patch.</translation>
    </message>
    <message>
        <source>The model wrote a tool call as plain text; tool_calls is missing</source>
        <translation>O modelo escreveu a chamada de ferramenta como texto; tool_calls está ausente</translation>
    </message>
    <message>
        <source>The tool call budget is used up and the model could not produce a closing summary. Check the tool execution log above.</source>
        <translation>O orçamento de chamadas de ferramenta foi esgotado e o modelo não conseguiu produzir um resumo de encerramento. Verifique o registro de execução das ferramentas acima.</translation>
    </message>
    <message>
        <source>Generation stalled for more than %1 s</source>
        <translation>A geração ficou parada por mais de %1 s</translation>
    </message>
    <message>
        <source>The response data is too large (over %1 MB)</source>
        <translation>Os dados da resposta são muito grandes (mais de %1 MB)</translation>
    </message>
    <message>
        <source>Failed to parse the response</source>
        <translation>Falha ao analisar a resposta</translation>
    </message>
    <message>
        <source>Arguments are not a JSON object</source>
        <translation>Os argumentos não são um objeto JSON</translation>
    </message>
    <message>
        <source>Running tool: %1</source>
        <translation>Executando ferramenta: %1</translation>
    </message>
    <message>
        <source>Running %1 asynchronous tools in parallel…</source>
        <translation>Executando %1 ferramentas assíncronas em paralelo…</translation>
    </message>
    <message>
        <source>Running %1 read-only tools in parallel…</source>
        <translation>Executando %1 ferramentas somente leitura em paralelo…</translation>
    </message>
    <message>
        <source>Several rounds of tool calls made no progress; asking the model to answer from the results so far</source>
        <translation>Várias rodadas de chamadas de ferramenta não trouxeram progresso; pedindo ao modelo que responda com os resultados obtidos até agora</translation>
    </message>
    <message>
        <source>Repeated reads or repeated failures detected; asking the model to answer from the results so far</source>
        <translation>Leituras repetidas ou falhas repetidas detectadas; pedindo ao modelo que responda com os resultados obtidos até agora</translation>
    </message>
    <message>
        <source>Waiting for the model…</source>
        <translation>Aguardando o modelo…</translation>
    </message>
    <message>
        <source>The wrap-up answer timed out (over %1 seconds); the current result was kept.</source>
        <translation>A resposta de encerramento excedeu o tempo (mais de %1 segundos); o resultado atual foi mantido.</translation>
    </message>
    <message>
        <source>Tool call timed out (no reply within %1 seconds)</source>
        <translation>Tempo esgotado na chamada da ferramenta (sem resposta em %1 segundos)</translation>
    </message>
    <message>
        <source>Tools were still running when the active-time limit was reached; wrapped up and kept the current result.</source>
        <translation>As ferramentas ainda estavam em execução quando o limite de tempo ativo foi atingido; encerrado e o resultado atual foi mantido.</translation>
    </message>
    <message>
        <source>The cumulative active-time limit has been reached (%1 minutes)</source>
        <translation>O limite acumulado de tempo ativo foi atingido (%1 minutos)</translation>
    </message>
    <message>
        <source>The active-time limit was reached and no wrap-up note could be generated; the current result was kept.</source>
        <translation>O limite de tempo ativo foi atingido e não foi possível gerar a nota de encerramento; o resultado atual foi mantido.</translation>
    </message>
</context>
<context>
    <name>AiCommandDialog</name>
    <message>
        <source>The AI asks to run a command</source>
        <translation>A IA solicita a execução de um comando</translation>
    </message>
    <message>
        <source>The AI assistant asks to run a command on this machine:</source>
        <translation>O assistente de IA solicita a execução de um comando nesta máquina:</translation>
    </message>
    <message>
        <source>Program: %1
Working directory: %2</source>
        <translation>Programa: %1
Diretório de trabalho: %2</translation>
    </message>
    <message>
        <source>Low</source>
        <translation>Baixo</translation>
    </message>
    <message>
        <source>Medium</source>
        <translation>Médio</translation>
    </message>
    <message>
        <source>High</source>
        <translation>Alto</translation>
    </message>
    <message>
        <source>Risk: %1</source>
        <translation>Risco: %1</translation>
    </message>
    <message>
        <source>Risk: %1 — %2</source>
        <translation>Risco: %1 — %2</translation>
    </message>
    <message>
        <source>Model note: %1</source>
        <translation>Nota do modelo: %1</translation>
    </message>
    <message>
        <source>Command:</source>
        <translation>Comando:</translation>
    </message>
    <message>
        <source>The command does not go through a shell and runs with the current user&apos;s privileges. Check what it does before running it; press Ctrl+Enter to run (Enter does not run it).</source>
        <translation>O comando não passa pelo shell e é executado com os privilégios do usuário atual. Verifique o que ele faz antes de executá-lo; pressione Ctrl+Enter para executar (Enter não executa).</translation>
    </message>
    <message>
        <source>For this run, the same command in the same directory is allowed automatically</source>
        <translation>Nesta execução, o mesmo comando no mesmo diretório é permitido automaticamente</translation>
    </message>
    <message>
        <source>Allowed automatically only when the program name, all arguments and the working directory match exactly; git read-only subcommands (status, log, diff, show, etc.) are allowed by &quot;subcommand + same project directory&quot;, so different arguments still match, but options such as --exec-path, --git-dir or --output, or write subcommands such as commit, merge or push, still require the exact command. Python scripts inside the project are remembered by &quot;script path + file contents&quot;, so other arguments still match, and the script must be confirmed again after it changes; python -m pytest / -m unittest are remembered per module, so other test arguments still match. The entries expire when you switch or close the project.</source>
        <translation>Permitido automaticamente somente quando o nome do programa, todos os argumentos e o diretório de trabalho coincidem exatamente; subcomandos git somente leitura (status, log, diff, show, etc.) são permitidos por &quot;subcomando + mesmo diretório do projeto&quot;, portanto argumentos diferentes ainda coincidem, mas opções como --exec-path, --git-dir ou --output, ou subcomandos de escrita como commit, merge ou push, ainda exigem o comando exato. Scripts Python dentro do projeto são lembrados por &quot;caminho do script + conteúdo do arquivo&quot;, portanto outros argumentos ainda coincidem, e o script deve ser confirmado novamente após alterações; python -m pytest / -m unittest são lembrados por módulo, portanto outros argumentos de teste ainda coincidem. As entradas expiram ao trocar ou fechar o projeto.</translation>
    </message>
    <message>
        <source>Allow permanently (removable from &quot;Command allow list...&quot; in the AI menu)</source>
        <translation>Permitir permanentemente (removível em &quot;Lista de comandos permitidos...&quot; no menu da IA)</translation>
    </message>
    <message>
        <source>This program runs scripts or build files from the project, so the same command line may behave differently after the repository changes; it can only be allowed automatically within this session.</source>
        <translation>Este programa executa scripts ou arquivos de compilação do projeto, portanto a mesma linha de comando pode se comportar de forma diferente após alterações no repositório; só pode ser permitido automaticamente nesta sessão.</translation>
    </message>
    <message>
        <source>Saved to the local configuration and valid long-term; it expires automatically after 30 days without use. git read-only subcommand entries are allowed per subcommand; the actual granularity is visible in &quot;Command allow list...&quot;.</source>
        <translation>Salvo na configuração local e válido a longo prazo; expira automaticamente após 30 dias sem uso. Entradas de subcomandos git somente leitura são permitidas por subcomando; a granularidade real é visível em &quot;Lista de comandos permitidos...&quot;.</translation>
    </message>
    <message>
        <source>Run (Ctrl+Enter)</source>
        <translation>Executar (Ctrl+Enter)</translation>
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
        <translation>Solicitação da IA</translation>
    </message>
    <message>
        <source>Before AI request: %1</source>
        <translation>Antes da solicitação da IA: %1</translation>
    </message>
    <message>
        <source>Preparing the workspace checkpoint…</source>
        <translation>Preparando o ponto de verificação do espaço de trabalho…</translation>
    </message>
    <message>
        <source>Failed to create the workspace checkpoint: %1</source>
        <translation>Falha ao criar o ponto de verificação do espaço de trabalho: %1</translation>
    </message>
    <message>
        <source>Workspace checkpoint created: %1</source>
        <translation>Ponto de verificação do espaço de trabalho criado: %1</translation>
    </message>
    <message>
        <source>The change suggested by the AI has no file path</source>
        <translation>A alteração sugerida pela IA não tem caminho de arquivo</translation>
    </message>
    <message>
        <source>The change suggested by the AI has an invalid path: %1</source>
        <translation>A alteração sugerida pela IA tem um caminho inválido: %1</translation>
    </message>
    <message>
        <source>%1 has unsaved changes in the editor and was skipped. Save or discard the changes and retry</source>
        <translation>%1 tem alterações não salvas no editor e foi ignorado. Salve ou descarte as alterações e tente novamente</translation>
    </message>
    <message>
        <source>Ignored the whole-file rewrite of %1 (%2 lines → %3 lines): for large files, edit in chunks with apply_patch</source>
        <translation>A reescrita completa de %1 foi ignorada (%2 linhas → %3 linhas): para arquivos grandes, edite em partes com apply_patch</translation>
    </message>
    <message>
        <source>The change suggested by the AI matches the current content; nothing to apply: %1</source>
        <translation>A alteração sugerida pela IA coincide com o conteúdo atual; nada a aplicar: %1</translation>
    </message>
    <message>
        <source>Discarded the change suggested by the AI: %1</source>
        <translation>A alteração sugerida pela IA foi descartada: %1</translation>
    </message>
    <message>
        <source>Applied the change suggested by the AI: %1</source>
        <translation>A alteração sugerida pela IA foi aplicada: %1</translation>
    </message>
    <message>
        <source>Applied the AI change: %1 (undo with Ctrl+Z, or roll it back from &quot;Edit history&quot;)</source>
        <translation>Alteração da IA aplicada: %1 (desfaça com Ctrl+Z ou reverta em &quot;Histórico de edições&quot;)</translation>
    </message>
    <message>
        <source>The deletion suggested by the AI has no file path</source>
        <translation>A exclusão sugerida pela IA não tem caminho de arquivo</translation>
    </message>
    <message>
        <source>The deletion suggested by the AI has an invalid path: %1</source>
        <translation>A exclusão sugerida pela IA tem um caminho inválido: %1</translation>
    </message>
    <message>
        <source>Cannot delete %1: the file does not exist or is not a regular file</source>
        <translation>Não é possível excluir %1: o arquivo não existe ou não é um arquivo regular</translation>
    </message>
    <message>
        <source>%1 has unsaved changes in the editor, so the deletion was skipped. Save or discard the changes first</source>
        <translation>%1 tem alterações não salvas no editor, portanto a exclusão foi ignorada. Salve ou descarte as alterações primeiro</translation>
    </message>
    <message>
        <source>This interface does not support deleting files</source>
        <translation>Esta interface não oferece suporte à exclusão de arquivos</translation>
    </message>
    <message>
        <source>Delete %1?

The file contents are recorded in &quot;Edit history&quot;, so they can be restored later.</source>
        <translation>Excluir %1?

O conteúdo do arquivo é registrado no &quot;Histórico de edições&quot;, portanto pode ser restaurado depois.</translation>
    </message>
    <message>
        <source>Delete file</source>
        <translation>Excluir arquivo</translation>
    </message>
    <message>
        <source>Discarded the deletion: %1</source>
        <translation>A exclusão foi descartada: %1</translation>
    </message>
    <message>
        <source>Failed to delete: %1</source>
        <translation>Falha ao excluir: %1</translation>
    </message>
    <message>
        <source>Deleted %1 (can be rolled back from &quot;Edit history&quot;)</source>
        <translation>%1 excluído (pode ser revertido em &quot;Histórico de edições&quot;)</translation>
    </message>
    <message>
        <source>There are no changes to apply</source>
        <translation>Não há alterações a aplicar</translation>
    </message>
    <message>
        <source>Missing file path</source>
        <translation>Caminho de arquivo ausente</translation>
    </message>
    <message>
        <source>Invalid path: %1</source>
        <translation>Caminho inválido: %1</translation>
    </message>
    <message>
        <source>The same file was changed more than once: %1</source>
        <translation>O mesmo arquivo foi alterado mais de uma vez: %1</translation>
    </message>
    <message>
        <source>%1 does not exist and cannot be deleted</source>
        <translation>%1 não existe e não pode ser excluído</translation>
    </message>
    <message>
        <source>%1 has unsaved changes in the editor; the deletion was skipped</source>
        <translation>%1 tem alterações não salvas no editor; a exclusão foi ignorada</translation>
    </message>
    <message>
        <source>%1 is over %2 lines; edit it in chunks with apply_patch</source>
        <translation>%1 tem mais de %2 linhas; edite em partes com apply_patch</translation>
    </message>
    <message>
        <source>%1 is not a text file; the rewrite was refused</source>
        <translation>%1 não é um arquivo de texto; a reescrita foi recusada</translation>
    </message>
    <message>
        <source>%1 has unsaved changes in the editor; save them first</source>
        <translation>%1 tem alterações não salvas no editor; salve-as primeiro</translation>
    </message>
    <message>
        <source>Canceled this multi-file change (no file was written):
%1</source>
        <translation>Esta alteração de vários arquivos foi cancelada (nenhum arquivo foi gravado):
%1</translation>
    </message>
    <message>
        <source>The change suggested by the AI matches the current content; nothing to apply</source>
        <translation>A alteração sugerida pela IA coincide com o conteúdo atual; nada a aplicar</translation>
    </message>
    <message>
        <source>The change matches the current content; nothing to apply</source>
        <translation>A alteração coincide com o conteúdo atual; nada a aplicar</translation>
    </message>
    <message>
        <source>  %1    +%2 -%3%4</source>
        <translation>  %1    +%2 -%3%4</translation>
    </message>
    <message>
        <source>(deleted)</source>
        <translation>(excluído)</translation>
    </message>
    <message>
        <source>(new)</source>
        <translation>(novo)</translation>
    </message>
    <message>
        <source>The AI suggests changing %1 files at once:

%2

Once confirmed, all of them are written at the same time.</source>
        <translation>A IA sugere alterar %1 arquivos de uma vez:

%2

Após a confirmação, todos serão gravados ao mesmo tempo.</translation>
    </message>
    <message>
        <source>Apply AI changes</source>
        <translation>Aplicar alterações da IA</translation>
    </message>
    <message>
        <source>Discarded the multi-file change suggested by the AI (%1 files)</source>
        <translation>A alteração de vários arquivos sugerida pela IA foi descartada (%1 arquivos)</translation>
    </message>
    <message>
        <source>The user canceled the apply</source>
        <translation>O usuário cancelou a aplicação</translation>
    </message>
    <message>
        <source>The file still exists</source>
        <translation>O arquivo ainda existe</translation>
    </message>
    <message>
        <source>Failed to write %1; rolled back every change from this operation: %2</source>
        <translation>Falha ao gravar %1; todas as alterações desta operação foram revertidas: %2</translation>
    </message>
    <message>
        <source>Write failed</source>
        <translation>Falha na gravação</translation>
    </message>
    <message>
        <source>Applied the AI changes to %1 files (roll the whole set back from the edit history)</source>
        <translation>As alterações da IA foram aplicadas a %1 arquivos (reverter o conjunto inteiro no histórico de edições)</translation>
    </message>
    <message>
        <source>Applied AI changes: %1 files</source>
        <translation>Alterações da IA aplicadas: %1 arquivos</translation>
    </message>
    <message>
        <source>The snapshot for this change record is unavailable</source>
        <translation>O snapshot deste registro de alteração não está disponível</translation>
    </message>
    <message>
        <source>Rollback failed; every rollback from this operation was undone:
%1</source>
        <translation>Falha na reversão; todas as reversões desta operação foram desfeitas:
%1</translation>
    </message>
    <message>
        <source>The file contents already match the target version</source>
        <translation>O conteúdo do arquivo já coincide com a versão de destino</translation>
    </message>
    <message>
        <source>Rolled back the AI change: %1</source>
        <translation>A alteração da IA foi revertida: %1</translation>
    </message>
    <message>
        <source>Rolled back to the version before the change: %1 files</source>
        <translation>Revertido para a versão anterior à alteração: %1 arquivos</translation>
    </message>
</context>
<context>
    <name>AiEditDialog</name>
    <message>
        <source>Change suggested by the AI</source>
        <translation>Alteração sugerida pela IA</translation>
    </message>
    <message>
        <source>File: %1    %2 line(s) added, %3 line(s) removed</source>
        <translation>Arquivo: %1    %2 linha(s) adicionada(s), %3 linha(s) removida(s)</translation>
    </message>
    <message>
        <source>Apply changes</source>
        <translation>Aplicar alterações</translation>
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
        <translation>Histórico de edições</translation>
    </message>
    <message>
        <source>Roll back to this version</source>
        <translation>Reverter para esta versão</translation>
    </message>
    <message>
        <source>Clear</source>
        <translation>Limpar</translation>
    </message>
    <message>
        <source>Clear all</source>
        <translation>Limpar tudo</translation>
    </message>
    <message>
        <source>Delete file</source>
        <translation>Excluir arquivo</translation>
    </message>
    <message>
        <source>Close</source>
        <translation>Fechar</translation>
    </message>
    <message>
        <source>%1    %2    +%3 -%4    %5</source>
        <translation>%1    %2    +%3 -%4    %5</translation>
    </message>
    <message>
        <source>AI edit</source>
        <translation>Edição da IA</translation>
    </message>
    <message>
        <source>Rollback</source>
        <translation>Reversão</translation>
    </message>
    <message>
        <source>Manual save</source>
        <translation>Salvamento manual</translation>
    </message>
    <message>
        <source>No edit history yet</source>
        <translation>Ainda não há histórico de edições</translation>
    </message>
    <message>
        <source>Snapshot for this record is unavailable: %1 (content too large or already pruned)</source>
        <translation>O snapshot deste registro não está disponível: %1 (conteúdo muito grande ou já removido)</translation>
    </message>
    <message>
        <source>Time: %1    File: %2    Change: %3 line(s) added, %4 line(s) removed</source>
        <translation>Hora: %1    Arquivo: %2    Alteração: %3 linha(s) adicionada(s), %4 linha(s) removida(s)</translation>
    </message>
    <message>
        <source>The snapshot of &quot;%1&quot; in this commit is unavailable, so the whole set cannot be rolled back.</source>
        <translation>O snapshot de &quot;%1&quot; neste commit não está disponível, portanto o conjunto inteiro não pode ser revertido.</translation>
    </message>
    <message>
        <source>This commit changed %1 files at once:
%2

Roll all of them back to the state before the change?
The rollback itself is recorded in the history, so you can roll back again.</source>
        <translation>Este commit alterou %1 arquivos de uma vez:
%2

Reverter todos para o estado anterior à alteração?
A própria reversão é registrada no histórico, portanto você pode reverter novamente.</translation>
    </message>
    <message>
        <source>Roll back %1 to the state before the change made at %2?
The rollback itself is recorded in the history, so you can roll back again.</source>
        <translation>Reverter %1 para o estado anterior à alteração feita em %2?
A própria reversão é registrada no histórico, portanto você pode reverter novamente.</translation>
    </message>
    <message>
        <source>Clear edit record</source>
        <translation>Limpar registro de edição</translation>
    </message>
    <message>
        <source>Delete the edit record of &quot;%1&quot; at %2?
The record can no longer be used for rollback after deletion.</source>
        <translation>Excluir o registro de edição de &quot;%1&quot; em %2?
Após a exclusão, o registro não poderá mais ser usado para reversão.</translation>
    </message>
    <message>
        <source>Delete all %1 edit records?
All snapshots will be removed and cannot be recovered.</source>
        <translation>Excluir todos os %1 registros de edição?
Todos os snapshots serão removidos e não poderão ser recuperados.</translation>
    </message>
    <message>
        <source>Delete the file &quot;%1&quot; created by AI?
The file will be removed from disk, all of its edit records will be cleared, unsaved changes will be lost, and this cannot be undone.</source>
        <translation>Excluir o arquivo &quot;%1&quot; criado pela IA?
O arquivo será removido do disco, todos os seus registros de edição serão limpos, alterações não salvas serão perdidas e isso não pode ser desfeito.</translation>
    </message>
</context>
<context>
    <name>AiHttpSettingsDialog</name>
    <message>
        <source>AI Model Settings</source>
        <translation>Configurações de modelos de IA</translation>
    </message>
    <message>
        <source>Add</source>
        <translation>Adicionar</translation>
    </message>
    <message>
        <source>Delete</source>
        <translation>Excluir</translation>
    </message>
    <message>
        <source>Confirm before switching</source>
        <translation>Confirmar antes de alterar</translation>
    </message>
    <message>
        <source>When the current session has already sent requests, ask before switching the AI backend or model; uncheck to stop asking.</source>
        <translation>Se a sessão já enviou solicitações, perguntar antes de alterar o backend ou o modelo de IA; desmarque para deixar de perguntar.</translation>
    </message>
    <message>
        <source>Shown in the model drop-down of the AI panel</source>
        <translation>Exibido no menu suspenso de modelos do painel da IA</translation>
    </message>
    <message>
        <source>You can enter a base URL (for example https://…/v1) and /chat/completions is appended automatically, or a full /chat/completions URL.</source>
        <translation>Você pode inserir uma URL base (por exemplo https://…/v1) e /chat/completions será anexado automaticamente, ou uma URL completa de /chat/completions.</translation>
    </message>
    <message>
        <source>Name</source>
        <translation>Nome</translation>
    </message>
    <message>
        <source>Preset</source>
        <translation>Predefinição</translation>
    </message>
    <message>
        <source>Request URL</source>
        <translation>URL da solicitação</translation>
    </message>
    <message>
        <source>Reset</source>
        <translation>Redefinir</translation>
    </message>
    <message>
        <source>Clear the saved public key fingerprint; the next connection asks for confirmation again</source>
        <translation>Limpa a impressão digital da chave pública salva; a próxima conexão pedirá confirmação novamente</translation>
    </message>
    <message>
        <source>Copy fingerprint</source>
        <translation>Copiar impressão digital</translation>
    </message>
    <message>
        <source>Copy the full public key fingerprint so it can be compared with the value from your administrator</source>
        <translation>Copia a impressão digital completa da chave pública para comparação com o valor fornecido pelo administrador</translation>
    </message>
    <message>
        <source>Handle certificate change…</source>
        <translation>Tratar alteração de certificado…</translation>
    </message>
    <message>
        <source>Show the differences between this certificate and the saved one, and decide by risk level whether to update the fingerprint</source>
        <translation>Mostra as diferenças entre este certificado e o salvo, e decide pelo nível de risco se atualizar a impressão digital</translation>
    </message>
    <message>
        <source>Copied</source>
        <translation>Copiado</translation>
    </message>
    <message>
        <source>API key</source>
        <translation>Chave de API</translation>
    </message>
    <message>
        <source>Model</source>
        <translation>Modelo</translation>
    </message>
    <message>
        <source>Available models</source>
        <translation>Modelos disponíveis</translation>
    </message>
    <message>
        <source> tokens</source>
        <translation> tokens</translation>
    </message>
    <message>
        <source>Context window of the current model. Before each request it is used to estimate the total size of system + history + tool results; when over budget, old tool results are stubbed first, then the oldest round is dropped.</source>
        <translation>Janela de contexto do modelo atual. Antes de cada solicitação ela é usada para estimar o tamanho total de system + histórico + resultados de ferramentas; ao exceder o orçamento, os resultados antigos são substituídos por marcadores e depois a rodada mais antiga é descartada.</translation>
    </message>
    <message>
        <source>Context window</source>
        <translation>Janela de contexto</translation>
    </message>
    <message>
        <source> rounds</source>
        <translation> rodadas</translation>
    </message>
    <message>
        <source>Hard limit on model round trips per answer. At about 5/8 the model is first asked to converge and conclude; at the hard limit tools are disabled and the answer is force-closed instead of failing outright.</source>
        <translation>Limite máximo de idas e voltas do modelo por resposta. Por volta de 5/8, o modelo é primeiro solicitado a convergir e concluir; no limite máximo, as ferramentas são desabilitadas e a resposta é forçada a fechar em vez de falhar diretamente.</translation>
    </message>
    <message>
        <source>Tool round limit</source>
        <translation>Limite de rodadas de ferramentas</translation>
    </message>
    <message>
        <source>Unlimited</source>
        <translation>Ilimitado</translation>
    </message>
    <message>
        <source>Upper limit on cumulative input tokens per answer. When reached, a dialog asks whether to extend the budget; 0 means unlimited. With roughly 65k tokens per round, 400k covers about 6 rounds.</source>
        <translation>Limite superior de tokens de entrada acumulados por resposta. Quando atingido, um diálogo pergunta se deve estender o orçamento; 0 significa ilimitado. Com cerca de 65k tokens por rodada, 400k cobre cerca de 6 rodadas.</translation>
    </message>
    <message>
        <source>Input token budget</source>
        <translation>Orçamento de tokens de entrada</translation>
    </message>
    <message>
        <source> CNY per million tokens</source>
        <translation> CNY por milhão de tokens</translation>
    </message>
    <message>
        <source>Price per input (prompt) token. Leave 0 to skip cost estimation, in which case the usage hint only shows token counts.</source>
        <translation>Preço por token de entrada (prompt). Deixe 0 para pular a estimativa de custo; nesse caso, a dica de uso mostra apenas a contagem de tokens.</translation>
    </message>
    <message>
        <source>Input price</source>
        <translation>Preço de entrada</translation>
    </message>
    <message>
        <source>Price per output (completion) token. Leave 0 to skip cost estimation.</source>
        <translation>Preço por token de saída (completion). Deixe 0 para pular a estimativa de custo.</translation>
    </message>
    <message>
        <source>Output price</source>
        <translation>Preço de saída</translation>
    </message>
    <message>
        <source> s</source>
        <translation> s</translation>
    </message>
    <message>
        <source>Automatic retries on network failures, HTTP 429 or 5xx (0 = no retry)</source>
        <translation>Tentativas automáticas em falhas de rede, HTTP 429 ou 5xx (0 = sem nova tentativa)</translation>
    </message>
    <message>
        <source>Optional: role description attached to every conversation</source>
        <translation>Opcional: descrição de papel anexada a cada conversa</translation>
    </message>
    <message>
        <source>Absolute cap for a single request; it is stopped unconditionally when reached</source>
        <translation>Limite absoluto de uma única solicitação; é interrompida incondicionalmente ao ser atingido</translation>
    </message>
    <message>
        <source>Timeout</source>
        <translation>Tempo esgotado</translation>
    </message>
    <message>
        <source>Max retries</source>
        <translation>Máximo de tentativas</translation>
    </message>
    <message>
        <source>System prompt</source>
        <translation>Prompt do sistema</translation>
    </message>
    <message>
        <source>Stream output (show as it is generated)</source>
        <translation>Saída em streaming (mostrar conforme é gerada)</translation>
    </message>
    <message>
        <source>Allow AI to edit files (must provide an edit code block in the reply)</source>
        <translation>Permitir que a IA edite arquivos (deve fornecer um bloco de código edit na resposta)</translation>
    </message>
    <message>
        <source>Automatic syntax check after edits (C/C++; diagnostics fed back in the same round on failure)</source>
        <translation>Verificação automática de sintaxe após edições (C/C++; os diagnósticos são devolvidos na mesma rodada em caso de falha)</translation>
    </message>
    <message>
        <source>After apply_patch / create_file stages a C/C++ file, run a compiler syntax check immediately; on failure, return file:line and diagnostics directly to the model instead of running a full build.</source>
        <translation>Após o apply_patch / create_file preparar um arquivo C/C++, execute imediatamente uma verificação de sintaxe com o compilador; em caso de falha, devolva file:line e os diagnósticos diretamente ao modelo, sem executar uma compilação completa.</translation>
    </message>
    <message>
        <source>Allow the AI to use project tools (files and code index)</source>
        <translation>Permitir que a IA use ferramentas do projeto (arquivos e índice de código)</translation>
    </message>
    <message>
        <source>The model can look up symbols, definitions, references, and call relationships, and can read files or list directories. Tools run locally and their results are sent back to the model, so an answer may involve several round trips. The model must support Function Calling.</source>
        <translation>O modelo pode consultar símbolos, definições, referências e relações de chamada, além de ler arquivos ou listar diretórios. As ferramentas são executadas localmente e seus resultados são enviados de volta ao modelo, portanto uma resposta pode envolver várias idas e voltas. O modelo deve oferecer suporte a Function Calling.</translation>
    </message>
    <message>
        <source>Allow the AI to run local commands (allow list, confirm in a dialog first)</source>
        <translation>Permitir que a IA execute comandos locais (lista de permissão, confirmar em um diálogo primeiro)</translation>
    </message>
    <message>
        <source>The model may request commands from the allow list such as adb, gradle or git. Commands do not go through a shell, and before each run the full command and working directory are shown so you decide whether to run it. The project tools above must also be enabled.</source>
        <translation>O modelo pode solicitar comandos da lista de permissão, como adb, gradle ou git. Os comandos não passam pelo shell e, antes de cada execução, o comando completo e o diretório de trabalho são mostrados para que você decida se executa. As ferramentas do projeto acima também devem estar habilitadas.</translation>
    </message>
    <message>
        <source>TLS public key fingerprint</source>
        <translation>Impressão digital da chave pública TLS</translation>
    </message>
    <message>
        <source>Note: each model stores its own endpoint, key and model name, and you can switch between them from the &quot;Model&quot; drop-down in the AI assistant panel. Keys are stored in plain text in the local configuration file, so do not enter them on a shared machine. On the first connection a dialog shows the certificate issuer and the full public key fingerprint; the request is sent and the fingerprint recorded only after you confirm. The fingerprint is used to detect later changes, so ordinary users do not need to judge whether the string itself is &quot;safe&quot;. When the fingerprint changes the request is aborted; you can review the old and new values on this page and update it only after accepting the risk. Tencent Cloud keys starting with sk-tp- belong to Token Plan: the endpoint must end with /plan/v3, and only models in the plan (such as hy3) are accessible.</source>
        <translation>Nota: cada modelo armazena seu próprio endpoint, chave e nome, e você pode alternar entre eles no menu suspenso &quot;Modelo&quot; do painel do assistente de IA. As chaves são armazenadas em texto simples no arquivo de configuração local, portanto não as digite em uma máquina compartilhada. Na primeira conexão, um diálogo mostra o emissor do certificado e a impressão digital completa da chave pública; a solicitação é enviada e a impressão digital registrada somente após a confirmação. A impressão digital é usada para detectar alterações posteriores, portanto usuários comuns não precisam julgar se a sequência em si é &quot;segura&quot;. Quando a impressão digital muda, a solicitação é abortada; você pode revisar os valores antigos e novos nesta página e atualizá-la somente após aceitar o risco. Chaves da Tencent Cloud que começam com sk-tp- pertencem ao Token Plan: o endpoint deve terminar com /plan/v3 e somente os modelos do plano (como hy3) são acessíveis.</translation>
    </message>
    <message>
        <source>Test</source>
        <translation>Testar</translation>
    </message>
    <message>
        <source>Clicking &quot;Test&quot; sends a ping request with the current model and shows the raw output here</source>
        <translation>Ao clicar em &quot;Testar&quot;, é enviada uma solicitação ping com o modelo atual e a saída bruta é exibida aqui</translation>
    </message>
    <message>
        <source>OK</source>
        <translation>OK</translation>
    </message>
    <message>
        <source>Cancel</source>
        <translation>Cancelar</translation>
    </message>
    <message>
        <source>Choose a preset…</source>
        <translation>Escolher uma predefinição…</translation>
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
        <translation>Novo modelo</translation>
    </message>
    <message>
        <source>Cannot delete</source>
        <translation>Não é possível excluir</translation>
    </message>
    <message>
        <source>Keep at least one model.</source>
        <translation>Mantenha pelo menos um modelo.</translation>
    </message>
    <message>
        <source>Unnamed model</source>
        <translation>Modelo sem nome</translation>
    </message>
    <message>
        <source>Context window (%1)</source>
        <translation>Janela de contexto (%1)</translation>
    </message>
    <message>
        <source>Incomplete model configuration</source>
        <translation>Configuração do modelo incompleta</translation>
    </message>
    <message>
        <source>Fill in at least the endpoint and the model name.</source>
        <translation>Preencha pelo menos o endpoint e o nome do modelo.</translation>
    </message>
    <message>
        <source>Insecure endpoint</source>
        <translation>Endpoint inseguro</translation>
    </message>
    <message>
        <source>Not pinned: on the first connection a dialog shows the certificate issuer and the full fingerprint; the request is recorded and sent only after you confirm.</source>
        <translation>Não fixado: na primeira conexão, um diálogo mostra o emissor do certificado e a impressão digital completa; a solicitação é registrada e enviada somente após a confirmação.</translation>
    </message>
    <message>
        <source>Pinned %1
%2 (SHA-256, full fingerprint)</source>
        <translation>Fixado %1
%2 (SHA-256, impressão digital completa)</translation>
    </message>
    <message>
        <source>
Plus %1 backup fingerprints (the connection still works when the server renews its certificate or a CDN node switches)</source>
        <translation>
Mais %1 impressões digitais de backup (a conexão ainda funciona quando o servidor renova o certificado ou um nó CDN muda)</translation>
    </message>
    <message>
        <source>
Issuer: %1</source>
        <translation>
Emissor: %1</translation>
    </message>
    <message>
        <source>
Valid: %1</source>
        <translation>
Validade: %1</translation>
    </message>
    <message>
        <source>
A certificate change was detected on this connection; click &quot;Handle certificate change…&quot; to review the differences.</source>
        <translation>
Uma alteração de certificado foi detectada nesta conexão; clique em &quot;Tratar alteração de certificado…&quot; para revisar as diferenças.</translation>
    </message>
    <message>
        <source>A certificate fingerprint change was detected: click &quot;Handle certificate change…&quot; above to compare the old and new values.</source>
        <translation>Uma alteração na impressão digital do certificado foi detectada: clique em &quot;Tratar alteração de certificado…&quot; acima para comparar os valores antigos e novos.</translation>
    </message>
    <message>
        <source>The certificate fingerprint was updated; retrying the aborted connection.</source>
        <translation>A impressão digital do certificado foi atualizada; tentando novamente a conexão abortada.</translation>
    </message>
    <message>
        <source>Reset certificate fingerprint</source>
        <translation>Redefinir impressão digital do certificado</translation>
    </message>
    <message>
        <source>Resetting forgets the saved fingerprint and the next connection asks for confirmation again.

Until then the application cannot detect a replaced certificate. Reset anyway?</source>
        <translation>A redefinição esquece a impressão digital salva e a próxima conexão pedirá confirmação novamente.

Até lá, o aplicativo não poderá detectar se o certificado foi substituído. Redefinir mesmo assim?</translation>
    </message>
    <message>
        <source>Certificate pinning cleared: the next connection asks for confirmation of the certificate fingerprint again.</source>
        <translation>Fixação de certificado limpa: a próxima conexão pedirá confirmação da impressão digital do certificado novamente.</translation>
    </message>
    <message>
        <source>(not probed yet)</source>
        <translation>(ainda não verificado)</translation>
    </message>
    <message>
        <source>Probing available models on %1…</source>
        <translation>Verificando modelos disponíveis em %1…</translation>
    </message>
    <message>
        <source>Probe failed: %1</source>
        <translation>Falha na verificação: %1</translation>
    </message>
    <message>
        <source>TLS certificate fingerprint changed</source>
        <translation>A impressão digital do certificado TLS mudou</translation>
    </message>
    <message>
        <source>The server certificate does not match the saved public key fingerprint, so the connection was aborted before the request body was sent.

This may be a normal renewal, a certificate change or a CDN node switch, but it may also mean an intermediate gateway is replacing the certificate. Once you trust the current network, click &quot;Test&quot; again and choose &quot;Review differences and decide…&quot; in the prompt to update the fingerprint.</source>
        <translation>O certificado do servidor não corresponde à impressão digital da chave pública salva, portanto a conexão foi abortada antes de o corpo da solicitação ser enviado.

Isso pode ser uma renovação normal, uma alteração de certificado ou uma mudança de nó CDN, mas também pode significar que um gateway intermediário está substituindo o certificado. Quando confiar na rede atual, clique em &quot;Testar&quot; novamente e escolha &quot;Revisar diferenças e decidir…&quot; no aviso para atualizar a impressão digital.</translation>
    </message>
    <message>
        <source>No certificate recorded</source>
        <translation>Nenhum certificado registrado</translation>
    </message>
    <message>
        <source>The first certificate confirmation was canceled and the probe request was not sent.

If you are not sure the current network is safe, switch to a trusted network and retry.</source>
        <translation>A primeira confirmação do certificado foi cancelada e a solicitação de verificação não foi enviada.

Se não tiver certeza de que a rede atual é segura, mude para uma rede confiável e tente novamente.</translation>
    </message>
    <message>
        <source>API key unavailable</source>
        <translation>Chave de API indisponível</translation>
    </message>
    <message>
        <source>Available models (%1): %2</source>
        <translation>Modelos disponíveis (%1): %2</translation>
    </message>
    <message>
        <source>This endpoint does not expose a model list; verified that the current model &quot;%1&quot; works.</source>
        <translation>Este endpoint não expõe uma lista de modelos; verificado que o modelo atual &quot;%1&quot; funciona.</translation>
    </message>
    <message>
        <source>— Finished —</source>
        <translation>— Concluído —</translation>
    </message>
    <message>
        <source>Failed: </source>
        <translation>Falha: </translation>
    </message>
    <message>
        <source>Test request sent to %1…</source>
        <translation>Solicitação de teste enviada para %1…</translation>
    </message>
</context>
<context>
    <name>AiModelProbe</name>
    <message>
        <source>Canceled: the certificate fingerprint of the first connection was not trusted, so the probe request was not sent.</source>
        <translation>Cancelado: a impressão digital do certificado da primeira conexão não foi confiável, portanto a solicitação de verificação não foi enviada.</translation>
    </message>
    <message>
        <source>The probe cannot be resumed after the certificate confirmation; please retry.</source>
        <translation>A verificação não pode ser retomada após a confirmação do certificado; tente novamente.</translation>
    </message>
    <message>
        <source>Aborted: the certificate fingerprint was not updated, so the probe request was not sent.</source>
        <translation>Abortado: a impressão digital do certificado não foi atualizada, portanto a solicitação de verificação não foi enviada.</translation>
    </message>
</context>
<context>
    <name>AiPanel</name>
    <message>
        <source>Command timed out</source>
        <translation>Tempo do comando esgotado</translation>
    </message>
    <message>
        <source>Command exited with code %1</source>
        <translation>O comando terminou com o código %1</translation>
    </message>
    <message>
        <source>Unknown error</source>
        <translation>Erro desconhecido</translation>
    </message>
    <message>
        <source>Cache</source>
        <translation>Cache</translation>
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
        <translation> · Nenhum teste encontrado (0 suites)</translation>
    </message>
    <message>
        <source> · Failed: %1</source>
        <translation> · Falhou: %1</translation>
    </message>
    <message>
        <source>%1: %2</source>
        <translation>%1: %2</translation>
    </message>
    <message>
        <source>Tool</source>
        <translation>Ferramenta</translation>
    </message>
    <message>
        <source>Path</source>
        <translation>Caminho</translation>
    </message>
    <message>
        <source>Arguments</source>
        <translation>Argumentos</translation>
    </message>
    <message>
        <source>Lines</source>
        <translation>Linhas</translation>
    </message>
    <message>
        <source>Yes</source>
        <translation>Sim</translation>
    </message>
    <message>
        <source>No</source>
        <translation>Não</translation>
    </message>
    <message>
        <source>Elapsed</source>
        <translation>Tempo decorrido</translation>
    </message>
    <message>
        <source>Result</source>
        <translation>Resultado</translation>
    </message>
    <message>
        <source>Exit code</source>
        <translation>Código de saída</translation>
    </message>
    <message>
        <source>Build directory</source>
        <translation>Diretório de compilação</translation>
    </message>
    <message>
        <source>Test</source>
        <translation>Testes</translation>
    </message>
    <message>
        <source>No tests found (0 suites)</source>
        <translation>Nenhum teste encontrado (0 suites)</translation>
    </message>
    <message>
        <source>Timeout</source>
        <translation>Tempo esgotado</translation>
    </message>
    <message>
        <source>Error</source>
        <translation>Erro</translation>
    </message>
    <message>
        <source>Output</source>
        <translation>Saída</translation>
    </message>
    <message>
        <source>Tool %1: %2</source>
        <translation>Ferramenta %1: %2</translation>
    </message>
    <message>
        <source>Roll back to before this request</source>
        <translation>Reverter para antes desta solicitação</translation>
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
        <translation>Pesquisar sessões (título ou conteúdo)</translation>
    </message>
    <message>
        <source>Cumulative AI active time in this session</source>
        <translation>Tempo ativo de IA acumulado nesta sessão</translation>
    </message>
    <message>
        <source>New session</source>
        <translation>Nova sessão</translation>
    </message>
    <message>
        <source>Rename</source>
        <translation>Renomear</translation>
    </message>
    <message>
        <source>Delete</source>
        <translation>Excluir</translation>
    </message>
    <message>
        <source>Thinking…</source>
        <translation>Pensando…</translation>
    </message>
    <message>
        <source>AI backend</source>
        <translation>Backend da IA</translation>
    </message>
    <message>
        <source>Model</source>
        <translation>Modelo</translation>
    </message>
    <message>
        <source>Choose a model for the current AI backend; you can also type a model name and press Enter to apply.</source>
        <translation>Escolha um modelo para o backend de IA atual; você também pode digitar um nome de modelo e pressionar Enter para aplicar.</translation>
    </message>
    <message>
        <source>TRAE CLI model</source>
        <translation>Modelo do TRAE CLI</translation>
    </message>
    <message>
        <source>Default model</source>
        <translation>Modelo padrão</translation>
    </message>
    <message>
        <source>Choose a built-in TRAE CLI model; leave empty to use the CLI default model.</source>
        <translation>Escolha um modelo integrado do TRAE CLI; deixe em branco para usar o modelo padrão do CLI.</translation>
    </message>
    <message>
        <source>Type your question; press Ctrl+Enter to send</source>
        <translation>Digite sua pergunta; pressione Ctrl+Enter para enviar</translation>
    </message>
    <message>
        <source>Include selected code</source>
        <translation>Incluir código selecionado</translation>
    </message>
    <message>
        <source>Include current file</source>
        <translation>Incluir arquivo atual</translation>
    </message>
    <message>
        <source>Show execution trace</source>
        <translation>Mostrar rastro de execução</translation>
    </message>
    <message>
        <source>Show the name, arguments, duration and result size of each AI tool call in the conversation</source>
        <translation>Mostrar o nome, os argumentos, a duração e o tamanho do resultado de cada chamada de ferramenta da IA na conversa</translation>
    </message>
    <message>
        <source>Read-only</source>
        <translation>Somente leitura</translation>
    </message>
    <message>
        <source>Workspace writable</source>
        <translation>Gravação no espaço de trabalho</translation>
    </message>
    <message>
        <source>Full access</source>
        <translation>Acesso total</translation>
    </message>
    <message>
        <source>Read-only: the AI cannot modify files. Workspace writable: it can read and modify the current project. Full access: it can also reach paths outside the project; use with caution.</source>
        <translation>Somente leitura: a IA não pode modificar arquivos. Gravação no espaço de trabalho: pode ler e modificar o projeto atual. Acesso total: também pode acessar caminhos fora do projeto; use com cautela.</translation>
    </message>
    <message>
        <source>Switch traecli permissions</source>
        <translation>Alterar permissões do traecli</translation>
    </message>
    <message>
        <source>Full access lets the AI read and modify files outside the project. Continue?</source>
        <translation>O acesso total permite que a IA leia e modifique arquivos fora do projeto. Continuar?</translation>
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
        <translation>Parar</translation>
    </message>
    <message>
        <source>Clear</source>
        <translation>Limpar</translation>
    </message>
    <message>
        <source>Export</source>
        <translation>Exportar</translation>
    </message>
    <message>
        <source>Export the current session as Markdown or plain text</source>
        <translation>Exportar a sessão atual como Markdown ou texto simples</translation>
    </message>
    <message>
        <source>Edit history</source>
        <translation>Histórico de edições</translation>
    </message>
    <message>
        <source>Command allow list</source>
        <translation>Lista de comandos permitidos</translation>
    </message>
    <message>
        <source>Review and revoke allowed commands, and toggle &quot;Allow all commands&quot;</source>
        <translation>Revisar e revogar comandos permitidos e alternar &quot;Permitir todos os comandos&quot;</translation>
    </message>
    <message>
        <source>Clear session</source>
        <translation>Limpar sessão</translation>
    </message>
    <message>
        <source>Clear the content of the current session?</source>
        <translation>Limpar o conteúdo da sessão atual?</translation>
    </message>
    <message>
        <source>Delete session</source>
        <translation>Excluir sessão</translation>
    </message>
    <message>
        <source>Delete the current session?</source>
        <translation>Excluir a sessão atual?</translation>
    </message>
    <message>
        <source>AI Model Settings</source>
        <translation>Configurações de modelos de IA</translation>
    </message>
    <message>
        <source>TRAE CLI Settings</source>
        <translation>Configuração do TRAE CLI</translation>
    </message>
    <message>
        <source>Manage API models, endpoint, and API key</source>
        <translation>Gerenciar modelos de API, endpoint e chave de API</translation>
    </message>
    <message>
        <source>Configure the TRAE CLI command, timeout, login method, and built-in models</source>
        <translation>Configurar o comando, tempo limite, método de login e modelos integrados do TRAE CLI</translation>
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
        <translation>Criar %1</translation>
    </message>
    <message>
        <source>Delete %1</source>
        <translation>Excluir %1</translation>
    </message>
    <message>
        <source>Committed %1 files: %2</source>
        <translation>Commit de %1 arquivos: %2</translation>
    </message>
    <message>
        <source>Discard staged changes</source>
        <translation>Descartar alterações preparadas</translation>
    </message>
    <message>
        <source>Discarded %1 staged files: %2</source>
        <translation>Descartados %1 arquivos preparados: %2</translation>
    </message>
    <message>
        <source>Running command: %1</source>
        <translation>Executando comando: %1</translation>
    </message>
    <message>
        <source>Build passed</source>
        <translation>Compilação concluída com sucesso</translation>
    </message>
    <message>
        <source>No tests found (0 suites, %1)</source>
        <translation>Nenhum teste encontrado (0 suítes, %1)</translation>
    </message>
    <message>
        <source>Tests passed</source>
        <translation>Testes aprovados</translation>
    </message>
    <message>
        <source>[Show %1 earlier messages (%2 earlier messages in total)](session:older)</source>
        <translation>[Mostrar %1 mensagens anteriores (%2 mensagens anteriores no total)](session:older)</translation>
    </message>
    <message>
        <source>Rename session</source>
        <translation>Renomear sessão</translation>
    </message>
    <message>
        <source>Session name (leave empty to derive it from the first question)</source>
        <translation>Nome da sessão (deixe em branco para derivar da primeira pergunta)</translation>
    </message>
    <message>
        <source>Markdown (*.md)</source>
        <translation>Markdown (*.md)</translation>
    </message>
    <message>
        <source>Export session</source>
        <translation>Exportar sessão</translation>
    </message>
    <message>
        <source>Markdown (*.md);;Plain text (*.txt);;Trace JSON (*.json)</source>
        <translation>Markdown (*.md);;Texto simples (*.txt);;JSON de rastreamento (*.json)</translation>
    </message>
    <message>
        <source>Export failed</source>
        <translation>Falha ao exportar</translation>
    </message>
    <message>
        <source>Cannot write file: %1</source>
        <translation>Não foi possível gravar o arquivo: %1</translation>
    </message>
    <message>
        <source>Exported session trace: %1</source>
        <translation>Rastreamento da sessão exportado: %1</translation>
    </message>
    <message>
        <source>%1
Exported at: %2

</source>
        <translation>%1
Exportado em: %2

</translation>
    </message>
    <message>
        <source>Exported at: %1</source>
        <translation>Exportado em: %1</translation>
    </message>
    <message>
        <source>[Tool] %1: %2

</source>
        <translation>[Ferramenta] %1: %2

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
        <translation>Usuário</translation>
    </message>
    <message>
        <source>AI</source>
        <translation>AI</translation>
    </message>
    <message>
        <source>Actions performed:
%1

</source>
        <translation>Ações executadas:
%1

</translation>
    </message>
    <message>
        <source>**Actions performed**

%1

</source>
        <translation>**Ações executadas**

%1

</translation>
    </message>
    <message>
        <source>Exported the current session: %1</source>
        <translation>Sessão atual exportada: %1</translation>
    </message>
    <message>
        <source>Running for %1 · %2</source>
        <translation>Em execução há %1 · %2</translation>
    </message>
    <message>
        <source>Running for %1
%2</source>
        <translation>Em execução há %1
%2</translation>
    </message>
    <message>
        <source>Total session time %1</source>
        <translation>Duração total da sessão %1</translation>
    </message>
    <message>
        <source>Session total: tokens %1 (input %2 / output %3)</source>
        <translation>Total da sessão: tokens %1 (entrada %2 / saída %3)</translation>
    </message>
    <message>
        <source> · Estimated cost ¥%1</source>
        <translation> · Custo estimado ¥%1</translation>
    </message>
    <message>
        <source> · Estimated cost ¥%1 (no price configured for some requests)</source>
        <translation> · Custo estimado ¥%1 (preço não configurado para algumas solicitações)</translation>
    </message>
    <message>
        <source> · No price configured; cost not estimated</source>
        <translation>· Preço não configurado; custo não estimado</translation>
    </message>
    <message>
        <source> · Cache hits %1 (%2%)</source>
        <translation> · Acertos de cache %1 (%2%)</translation>
    </message>
    <message>
        <source>Running in background</source>
        <translation>Executando em segundo plano</translation>
    </message>
    <message>
        <source>Status</source>
        <translation>Estado</translation>
    </message>
    <message>
        <source>Background task</source>
        <translation>Tarefa em segundo plano</translation>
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
        <translation>Configurações do TRAE CLI</translation>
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
        <translation>Autoteste de loopback (sem rede)</translation>
    </message>
    <message>
        <source>Leave empty to use the TRAE CLI default model</source>
        <translation>Deixe em branco para usar o modelo padrão do TRAE CLI</translation>
    </message>
    <message>
        <source>Suggestions come from `traecli models`; you can also type a model name directly.</source>
        <translation>As sugestões vêm de `traecli models`; você também pode digitar um nome de modelo diretamente.</translation>
    </message>
    <message>
        <source>Preset</source>
        <translation>Predefinição</translation>
    </message>
    <message>
        <source>Model</source>
        <translation>Modelo</translation>
    </message>
    <message>
        <source>Status</source>
        <translation>Status</translation>
    </message>
    <message>
        <source>Advanced settings</source>
        <translation>Configurações avançadas</translation>
    </message>
    <message>
        <source>e.g. traecli exec --color never -</source>
        <translation>Ex.: traecli exec --color never -</translation>
    </message>
    <message>
        <source>Leave empty to use the current project root</source>
        <translation>Deixe em branco para usar a raiz do projeto atual</translation>
    </message>
    <message>
        <source> s</source>
        <translation> s</translation>
    </message>
    <message>
        <source>Cumulative time limit excluding tool execution; the timer pauses while tools run, so long scripts can be followed to completion</source>
        <translation>Limite de tempo acumulado excluindo a execução de ferramentas; o cronômetro pausa enquanto as ferramentas executam, então scripts longos podem ser acompanhados até o fim</translation>
    </message>
    <message>
        <source>If no output arrives within this period, the request is treated as stuck and stopped</source>
        <translation>Se nenhuma saída chegar neste período, a solicitação é tratada como travada e interrompida</translation>
    </message>
    <message>
        <source>Local encoding</source>
        <translation>Codificação local</translation>
    </message>
    <message>
        <source>JSONL protocol</source>
        <translation>Protocolo JSONL</translation>
    </message>
    <message>
        <source>Plain-text prompt</source>
        <translation>Prompt de texto simples</translation>
    </message>
    <message>
        <source>traecli event stream</source>
        <translation>Fluxo de eventos do traecli</translation>
    </message>
    <message>
        <source>One per line, e.g. KEY=VALUE</source>
        <translation>Um por linha, no formato KEY=VALUE</translation>
    </message>
    <message>
        <source>Browse…</source>
        <translation>Procurar…</translation>
    </message>
    <message>
        <source>Command</source>
        <translation>Comando</translation>
    </message>
    <message>
        <source>Working directory</source>
        <translation>Diretório de trabalho</translation>
    </message>
    <message>
        <source>Request mode</source>
        <translation>Modo de solicitação</translation>
    </message>
    <message>
        <source>Timeout</source>
        <translation>Tempo esgotado</translation>
    </message>
    <message>
        <source>Idle timeout</source>
        <translation>Tempo limite de inatividade</translation>
    </message>
    <message>
        <source>Output encoding</source>
        <translation>Codificação de saída</translation>
    </message>
    <message>
        <source>Environment variables</source>
        <translation>Variáveis de ambiente</translation>
    </message>
    <message>
        <source>Test</source>
        <translation>Testar</translation>
    </message>
    <message>
        <source>Sign in</source>
        <translation>Entrar</translation>
    </message>
    <message>
        <source>Sign out</source>
        <translation>Sair</translation>
    </message>
    <message>
        <source>Click Test to send a ping request; the raw output is shown here</source>
        <translation>Clique em Testar para enviar uma solicitação ping; a saída bruta é exibida aqui</translation>
    </message>
    <message>
        <source>OK</source>
        <translation>OK</translation>
    </message>
    <message>
        <source>Cancel</source>
        <translation>Cancelar</translation>
    </message>
    <message>
        <source>A sign-in terminal has been opened; this window re-checks automatically when you come back.</source>
        <translation>Um terminal de login foi aberto; esta janela verifica novamente automaticamente quando você voltar.</translation>
    </message>
    <message>
        <source>The current command is not traecli; sign-in status is not checked.</source>
        <translation>O comando atual não é traecli; o status de login não é verificado.</translation>
    </message>
    <message>
        <source>traecli was not found. Install it first, or expand &quot;Advanced settings&quot; to specify the executable path.</source>
        <translation>traecli não foi encontrado. Instale-o primeiro ou expanda &quot;Configurações avançadas&quot; para especificar o caminho do executável.</translation>
    </message>
    <message>
        <source>traecli detected: %1</source>
        <translation>traecli detectado: %1</translation>
    </message>
    <message>
        <source>Current account: %1 (%2)</source>
        <translation>Conta atual: %1 (%2)</translation>
    </message>
    <message>
        <source>Current account: %1</source>
        <translation>Conta atual: %1</translation>
    </message>
    <message>
        <source>Current account: not signed in</source>
        <translation>Conta atual: não autenticado</translation>
    </message>
    <message>
        <source>Sign out of the current TRAE CLI account?</source>
        <translation>Sair da conta atual do TRAE CLI?</translation>
    </message>
    <message>
        <source>Confirm</source>
        <translation>Confirmar</translation>
    </message>
    <message>
        <source>Sign-in status: signing out…</source>
        <translation>Status de login: saindo…</translation>
    </message>
    <message>
        <source>Sign-in status: checking…</source>
        <translation>Status de login: verificando…</translation>
    </message>
    <message>
        <source>Sign-in status: unknown (the command did not respond)</source>
        <translation>Status de login: desconhecido (o comando não respondeu)</translation>
    </message>
    <message>
        <source>Sign-in status: signed in</source>
        <translation>Status de login: sessão iniciada</translation>
    </message>
    <message>
        <source>Sign-in status: not signed in; click &quot;Sign in&quot;</source>
        <translation>Status de login: não autenticado; clique em &quot;Entrar&quot;</translation>
    </message>
    <message>
        <source>Sign-in status: unknown</source>
        <translation>Status de login: desconhecido</translation>
    </message>
    <message>
        <source>Select the traecli executable</source>
        <translation>Selecionar o executável do traecli</translation>
    </message>
    <message>
        <source>Note: run traecli login first. The command uses --json to emit an event stream, and only the final answer is shown; reasoning and tool calls are hidden. At the bottom of the AI panel you can switch traecli permissions: read-only / workspace writable (default; the AI can read and modify the current project) / full access (it can also reach paths outside the project). If you only want the AI to see the current file, tick &quot;Include current file&quot; to put the content into the prompt.</source>
        <translation>Nota: execute traecli login primeiro. O comando usa --json para emitir um fluxo de eventos, e apenas a resposta final é mostrada; o raciocínio e as chamadas de ferramentas ficam ocultos. Na parte inferior do painel de IA você pode alternar as permissões do traecli: somente leitura / gravação no espaço de trabalho (padrão; a IA pode ler e modificar o projeto atual) / acesso total (também pode acessar caminhos fora do projeto). Se quiser que a IA veja apenas o arquivo atual, marque «Incluir arquivo atual» para colocar o conteúdo no prompt.</translation>
    </message>
    <message>
        <source>Note: the loopback self-test is offline and only echoes one protocol message, just to confirm the channel works.</source>
        <translation>Nota: o auto-teste de loopback é offline e apenas ecoa uma mensagem de protocolo, apenas para confirmar que o canal funciona.</translation>
    </message>
    <message>
        <source>Note: the JSONL protocol writes the request to the command&apos;s stdin as one line of JSON (then closes it) and reads stdout line by line, showing non-JSON lines as plain text; plain-text mode writes only the question itself.</source>
        <translation>Nota: o protocolo JSONL grava a solicitação no stdin do comando como uma linha de JSON (depois o fecha) e lê o stdout linha a linha, mostrando linhas não-JSON como texto simples; o modo texto simples grava apenas a pergunta e espera a resposta completa no stdout.</translation>
    </message>
    <message>
        <source>— Finished —</source>
        <translation>— Concluído —</translation>
    </message>
    <message>
        <source>Failed: </source>
        <translation>Falha: </translation>
    </message>
    <message>
        <source>Test request sent…</source>
        <translation>Solicitação de teste enviada…</translation>
    </message>
</context>
<context>
    <name>ClangIndex</name>
    <message>
        <source>libclang major version %1 is lower than the required %2; the symbol index may be incomplete</source>
        <translation>A versão principal do libclang %1 é inferior à exigida %2; o índice de símbolos pode ficar incompleto</translation>
    </message>
    <message>
        <source>libclang index is not initialized</source>
        <translation>Índice do libclang não inicializado</translation>
    </message>
    <message>
        <source>Parse failed: </source>
        <translation>Falha na análise: </translation>
    </message>
</context>
<context>
    <name>CodeEditor</name>
    <message>
        <source>Cannot open file: </source>
        <translation>Não foi possível abrir o arquivo: </translation>
    </message>
    <message>
        <source>File has no associated path</source>
        <translation>O arquivo ainda não tem um caminho associado</translation>
    </message>
    <message>
        <source>The file was modified by another program; saving was blocked: </source>
        <translation>O arquivo foi modificado por outro programa; a gravação foi bloqueada:</translation>
    </message>
    <message>
        <source>Cannot write file: </source>
        <translation>Não foi possível gravar o arquivo: </translation>
    </message>
    <message>
        <source>Error</source>
        <translation>Erro</translation>
    </message>
    <message>
        <source>Warning</source>
        <translation>Aviso</translation>
    </message>
    <message>
        <source>Information</source>
        <translation>Informação</translation>
    </message>
    <message>
        <source>Go to Definition</source>
        <translation>Ir para a definição</translation>
    </message>
    <message>
        <source>Go to Prototype</source>
        <translation>Ir para o protótipo</translation>
    </message>
    <message>
        <source>Find Callers</source>
        <translation>Localizar chamadores</translation>
    </message>
    <message>
        <source>Rename symbol…</source>
        <translation>Renomear símbolo…</translation>
    </message>
    <message>
        <source>Ask AI</source>
        <translation>Perguntar à IA</translation>
    </message>
</context>
<context>
    <name>CommandAllowList</name>
    <message>
        <source>git subcommand is missing</source>
        <translation>falta o subcomando do git</translation>
    </message>
    <message>
        <source>Read-only version/help query</source>
        <translation>Consulta de versão/ajuda somente leitura</translation>
    </message>
    <message>
        <source>Switches the repository or injects configuration; needs manual confirmation</source>
        <translation>Troca o repositório ou injeta configuração; exige confirmação manual</translation>
    </message>
    <message>
        <source>Contains an unrecognized git global option</source>
        <translation>Contém uma opção global do git não reconhecida</translation>
    </message>
    <message>
        <source>No git subcommand specified</source>
        <translation>Nenhum subcomando do git especificado</translation>
    </message>
    <message>
        <source>Contains options that may run external programs or read/write files outside the project</source>
        <translation>Contém opções que podem executar programas externos ou ler/gravar arquivos fora do projeto</translation>
    </message>
    <message>
        <source>Read-only query; writes no files and uses no network</source>
        <translation>Consulta somente leitura; não grava arquivos nem usa a rede</translation>
    </message>
    <message>
        <source>Deletes or rewrites branches</source>
        <translation>Exclui ou reescreve ramificações</translation>
    </message>
    <message>
        <source>Read-only branch query</source>
        <translation>Consulta de ramificações somente leitura</translation>
    </message>
    <message>
        <source>Creates a branch</source>
        <translation>Cria uma ramificação</translation>
    </message>
    <message>
        <source>Deletes tags</source>
        <translation>Exclui etiquetas</translation>
    </message>
    <message>
        <source>Read-only tag query</source>
        <translation>Consulta de etiquetas somente leitura</translation>
    </message>
    <message>
        <source>Creates a tag</source>
        <translation>Cria uma etiqueta</translation>
    </message>
    <message>
        <source>Read-only remote configuration query</source>
        <translation>Consulta da configuração remota somente leitura</translation>
    </message>
    <message>
        <source>Contacts the remote repository</source>
        <translation>Acessa o repositório remoto</translation>
    </message>
    <message>
        <source>Modifies the remote configuration</source>
        <translation>Modifica a configuração remota</translation>
    </message>
    <message>
        <source>Modifies the local or global git configuration</source>
        <translation>Modifica a configuração local ou global do git</translation>
    </message>
    <message>
        <source>Read-only git configuration query</source>
        <translation>Consulta da configuração do git somente leitura</translation>
    </message>
    <message>
        <source>Writes the repository configuration</source>
        <translation>Grava a configuração do repositório</translation>
    </message>
    <message>
        <source>Read-only stash query</source>
        <translation>Consulta do stash somente leitura</translation>
    </message>
    <message>
        <source>Discards stash contents</source>
        <translation>Descarta o conteúdo do stash</translation>
    </message>
    <message>
        <source>Modifies the stash</source>
        <translation>Modifica o stash</translation>
    </message>
    <message>
        <source>Read-only reflog query</source>
        <translation>Consulta do reflog somente leitura</translation>
    </message>
    <message>
        <source>Deletes reflog entries</source>
        <translation>Exclui entradas do reflog</translation>
    </message>
    <message>
        <source>Modifies the reflog</source>
        <translation>Modifica o reflog</translation>
    </message>
    <message>
        <source>Read-only worktree query</source>
        <translation>Consulta de árvores de trabalho somente leitura</translation>
    </message>
    <message>
        <source>Creates a worktree</source>
        <translation>Cria uma árvore de trabalho</translation>
    </message>
    <message>
        <source>Deletes or rewrites worktrees</source>
        <translation>Exclui ou reescreve árvores de trabalho</translation>
    </message>
    <message>
        <source>Read-only submodule query</source>
        <translation>Consulta de submódulos somente leitura</translation>
    </message>
    <message>
        <source>Runs commands or contacts remote submodules</source>
        <translation>Executa comandos ou acessa submódulos remotos</translation>
    </message>
    <message>
        <source>Removes the submodule working tree</source>
        <translation>Remove a árvore de trabalho do submódulo</translation>
    </message>
    <message>
        <source>Modifies the submodule configuration</source>
        <translation>Modifica a configuração dos submódulos</translation>
    </message>
    <message>
        <source>Read-only git notes query</source>
        <translation>Consulta de notas do git somente leitura</translation>
    </message>
    <message>
        <source>Modifies git notes</source>
        <translation>Modifica as notas do git</translation>
    </message>
    <message>
        <source>Uses the network, rewrites history or handles credentials</source>
        <translation>Usa a rede, reescreve o histórico ou manipula credenciais</translation>
    </message>
    <message>
        <source>Only previews what clean would remove; deletes nothing</source>
        <translation>Apenas visualiza o resultado da limpeza; não exclui arquivos</translation>
    </message>
    <message>
        <source>Deletes untracked files</source>
        <translation>Exclui arquivos não rastreados</translation>
    </message>
    <message>
        <source>Discards workspace changes</source>
        <translation>Descarta as alterações do espaço de trabalho</translation>
    </message>
    <message>
        <source>Moves branches or the index</source>
        <translation>Move ramificações ou o índice</translation>
    </message>
    <message>
        <source>May overwrite or discard workspace changes</source>
        <translation>Pode sobrescrever ou descartar alterações do espaço de trabalho</translation>
    </message>
    <message>
        <source>Switches branches or restores files</source>
        <translation>Troca de ramificação ou restaura arquivos</translation>
    </message>
    <message>
        <source>Overwrites workspace files</source>
        <translation>Sobrescreve arquivos do espaço de trabalho</translation>
    </message>
    <message>
        <source>Switches branches</source>
        <translation>Troca de ramificação</translation>
    </message>
    <message>
        <source>Modifies the index</source>
        <translation>Modifica o índice</translation>
    </message>
    <message>
        <source>Deletes workspace files</source>
        <translation>Exclui arquivos do espaço de trabalho</translation>
    </message>
    <message>
        <source>Modifies the repository or workspace</source>
        <translation>Modifica o repositório ou o espaço de trabalho</translation>
    </message>
    <message>
        <source>Contacts the remote and updates local refs</source>
        <translation>Acessa o remoto e atualiza as referências locais</translation>
    </message>
    <message>
        <source>Unrecognized git subcommand, treated as high risk</source>
        <translation>Subcomando do git não reconhecido, tratado como risco alto</translation>
    </message>
    <message>
        <source>An interactive interpreter may stay open for a long time</source>
        <translation>Um interpretador interativo pode ficar aberto por muito tempo</translation>
    </message>
    <message>
        <source>Runs arbitrary Python code</source>
        <translation>Executa código Python arbitrário</translation>
    </message>
    <message>
        <source>Runs test code from the project</source>
        <translation>Executa código de teste do projeto</translation>
    </message>
    <message>
        <source>Loads and runs an arbitrary Python module</source>
        <translation>Carrega e executa um módulo Python arbitrário</translation>
    </message>
    <message>
        <source>Runs code from standard input</source>
        <translation>Executa código da entrada padrão</translation>
    </message>
    <message>
        <source>Runs a script from the project</source>
        <translation>Executa um script do projeto</translation>
    </message>
    <message>
        <source>Cannot tell what Python will run</source>
        <translation>Não é possível saber o que o Python vai executar</translation>
    </message>
    <message>
        <source>No adb subcommand specified</source>
        <translation>Nenhum subcomando do adb especificado</translation>
    </message>
    <message>
        <source>Read-only device status query</source>
        <translation>Consulta do estado do dispositivo somente leitura</translation>
    </message>
    <message>
        <source>Reads the log once</source>
        <translation>Lê o log uma única vez</translation>
    </message>
    <message>
        <source>Streams the log continuously and may not exit</source>
        <translation>Lê o log continuamente e pode não terminar</translation>
    </message>
    <message>
        <source>Modifies the device or runs commands on it</source>
        <translation>Modifica o dispositivo ou executa comandos nele</translation>
    </message>
    <message>
        <source>Operates on the device</source>
        <translation>Opera no dispositivo</translation>
    </message>
    <message>
        <source>Runs scripts or installs files</source>
        <translation>Executa scripts ou instala arquivos</translation>
    </message>
    <message>
        <source>Configures or builds the project</source>
        <translation>Configura ou compila o projeto</translation>
    </message>
    <message>
        <source>Deletes build artifacts</source>
        <translation>Exclui artefatos de compilação</translation>
    </message>
    <message>
        <source>Read-only build graph query</source>
        <translation>Consulta do grafo de compilação somente leitura</translation>
    </message>
    <message>
        <source>Builds the project</source>
        <translation>Compila o projeto</translation>
    </message>
    <message>
        <source>Writes to system directories</source>
        <translation>Grava em diretórios do sistema</translation>
    </message>
    <message>
        <source>Only lists test cases</source>
        <translation>Apenas lista os casos de teste</translation>
    </message>
    <message>
        <source>Runs tests</source>
        <translation>Executa os testes</translation>
    </message>
    <message>
        <source>Runs build tasks</source>
        <translation>Executa tarefas de compilação</translation>
    </message>
    <message>
        <source>Uses the network or modifies dependencies</source>
        <translation>Usa a rede ou modifica dependências</translation>
    </message>
    <message>
        <source>Builds or tests the project</source>
        <translation>Compila ou testa o projeto</translation>
    </message>
    <message>
        <source>Read-only version query</source>
        <translation>Consulta de versão somente leitura</translation>
    </message>
    <message>
        <source>Runs code or accesses the network</source>
        <translation>Executa código ou acessa a rede</translation>
    </message>
    <message>
        <source>Uses the network or runs install scripts</source>
        <translation>Usa a rede ou executa scripts de instalação</translation>
    </message>
    <message>
        <source>Runs project scripts</source>
        <translation>Executa scripts do projeto</translation>
    </message>
    <message>
        <source>Runs project code</source>
        <translation>Executa código do projeto</translation>
    </message>
    <message>
        <source>Compiles and writes output files</source>
        <translation>Compila e grava arquivos de saída</translation>
    </message>
    <message>
        <source>Unrecognized program, treated as high risk</source>
        <translation>Programa não reconhecido, tratado como risco alto</translation>
    </message>
    <message>
        <source>Deletes or overwrites files, destroys devices or changes system state</source>
        <translation>Exclui ou sobrescreve arquivos, destrói dispositivos ou altera o estado do sistema</translation>
    </message>
    <message>
        <source>Recursively changes permissions or ownership, possibly affecting files outside the project</source>
        <translation>Altera permissões ou proprietário recursivamente, podendo afetar arquivos fora do projeto</translation>
    </message>
    <message>
        <source>find deletes files or runs external programs</source>
        <translation>find exclui arquivos ou executa programas externos</translation>
    </message>
    <message>
        <source>rsync --delete removes extra files at the destination</source>
        <translation>rsync --delete remove arquivos extras no destino</translation>
    </message>
    <message>
        <source>git rm deletes workspace files</source>
        <translation>git rm exclui arquivos do espaço de trabalho</translation>
    </message>
    <message>
        <source>git reset --hard discards workspace changes</source>
        <translation>git reset --hard descarta as alterações do espaço de trabalho</translation>
    </message>
    <message>
        <source>git clean deletes untracked files</source>
        <translation>git clean exclui arquivos não rastreados</translation>
    </message>
    <message>
        <source>Force push rewrites the remote history</source>
        <translation>O push forçado reescreve o histórico remoto</translation>
    </message>
    <message>
        <source>Deletes a branch</source>
        <translation>Exclui uma ramificação</translation>
    </message>
    <message>
        <source>git checkout overwrites workspace files</source>
        <translation>git checkout sobrescreve arquivos do espaço de trabalho</translation>
    </message>
    <message>
        <source>git restore overwrites workspace files</source>
        <translation>git restore sobrescreve arquivos do espaço de trabalho</translation>
    </message>
    <message>
        <source>Discards stash entries</source>
        <translation>Descarta as entradas do stash</translation>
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
        <translation>Comandos que correspondem à lista de permissão não mostram mais um diálogo; o painel da IA deixa uma nota em vez disso. A maioria das entradas expira após 30 dias sem uso.</translation>
    </message>
    <message>
        <source>Allow all commands (only destructive ones such as rm, dd or git reset --hard still need confirmation)</source>
        <translation>Permitir todos os comandos (apenas comandos destrutivos como rm, dd ou git reset --hard ainda exigem confirmação)</translation>
    </message>
    <message>
        <source>Applies globally and stays on when you switch projects. While enabled, the program allow list no longer applies and commands for building, testing or querying run directly; commands that delete or overwrite data, such as rm, dd, mkfs, truncate or git reset --hard, still show a dialog every time.</source>
        <translation>Aplica-se globalmente e permanece ativo ao trocar de projetos. Enquanto ativado, a lista de programas permitidos deixa de se aplicar; comandos de compilação, teste e consulta são executados diretamente.</translation>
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
        <translation>Diretório de trabalho</translation>
    </message>
    <message>
        <source>Scope / Usage</source>
        <translation>Escopo / Uso</translation>
    </message>
    <message>
        <source>Close</source>
        <translation>Fechar</translation>
    </message>
    <message>
        <source>Remove selected</source>
        <translation>Remover selecionados</translation>
    </message>
    <message>
        <source>Clear all</source>
        <translation>Limpar tudo</translation>
    </message>
    <message>
        <source>%1 · %2 · used %3 times · %4</source>
        <translation>%1 · %2 · usado %3 vezes · %4</translation>
    </message>
    <message>
        <source>(no allow records for the current project)</source>
        <translation>(nenhum registro de permissão para o projeto atual)</translation>
    </message>
</context>
<context>
    <name>CommandRunner</name>
    <message>
        <source>There are staged changes that have not been applied yet (%1). Call commit_edits first so the user can confirm applying them, then start the build again; otherwise the build or test still uses the old code on disk.</source>
        <translation>Há alterações preparadas que ainda não foram aplicadas (%1). Chame commit_edits primeiro para que o usuário confirme a aplicação e, em seguida, inicie a compilação novamente; caso contrário, a compilação ou o teste ainda usará o código antigo no disco.</translation>
    </message>
    <message>
        <source>All commands allowed (except destructive ones): %1</source>
        <translation>Todos os comandos permitidos (exceto os destrutivos): %1</translation>
    </message>
    <message>
        <source>Allowed automatically by the command allow list: %1</source>
        <translation>Permitido automaticamente pela lista de comandos permitidos: %1</translation>
    </message>
    <message>
        <source>The model rated this a higher risk than the local assessment: %1</source>
        <translation>O modelo classificou isto como de risco maior do que a avaliação local: %1</translation>
    </message>
    <message>
        <source>Low-risk command allowed automatically (%1): %2</source>
        <translation>Comando de baixo risco permitido automaticamente (%1): %2</translation>
    </message>
    <message>
        <source>Allowed a python call already confirmed in this session: %1</source>
        <translation>Uma chamada python já confirmada nesta sessão foi permitida: %1</translation>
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
        <translation>A solicitação anterior ainda está em andamento</translation>
    </message>
    <message>
        <source>No external command configured; set one in AI Settings</source>
        <translation>Nenhum comando externo configurado; defina um nas Configurações de IA</translation>
    </message>
    <message>
        <source>The external command is empty</source>
        <translation>O comando externo está vazio</translation>
    </message>
    <message>
        <source>The previous traecli session expired; resending the conversation context this round</source>
        <translation>A sessão traecli anterior expirou; o contexto da conversa está sendo reenviado nesta rodada</translation>
    </message>
    <message>
        <source>Cannot start command: %1</source>
        <translation>Não foi possível iniciar o comando: %1</translation>
    </message>
    <message>
        <source>The external command reported an error</source>
        <translation>O comando externo relatou um erro</translation>
    </message>
    <message>
        <source>Still working…</source>
        <translation>Ainda processando…</translation>
    </message>
    <message>
        <source>Running command: %1</source>
        <translation>Executando comando: %1</translation>
    </message>
    <message>
        <source>Running command…</source>
        <translation>Executando comando…</translation>
    </message>
    <message>
        <source>Thinking…</source>
        <translation>Pensando…</translation>
    </message>
    <message>
        <source>Background task finished</source>
        <translation>A tarefa em segundo plano terminou</translation>
    </message>
    <message>
        <source>Background task status: %1</source>
        <translation>Status da tarefa em segundo plano: %1</translation>
    </message>
    <message>
        <source>Failed to resume the traecli session; the expired session was cleared and the context will be resent next round</source>
        <translation>Falha ao retomar a sessão traecli; a sessão expirada foi removida e o contexto será reenviado na próxima rodada</translation>
    </message>
    <message>
        <source>The command terminated abnormally (exit code %1)</source>
        <translation>O comando terminou de forma anormal (código de saída %1)</translation>
    </message>
    <message>
        <source>The traecli session ended unexpectedly</source>
        <translation>A sessão traecli terminou inesperadamente</translation>
    </message>
    <message>
        <source>traecli did not finish this turn; it may have failed during a tool call</source>
        <translation>O traecli não concluiu esta rodada; pode ter falhado durante uma chamada de ferramenta</translation>
    </message>
    <message>
        <source>traecli returned no final answer (it may be unable to read files because the local sandbox is unavailable). Tick &quot;Attach current file&quot; and retry.</source>
        <translation>O traecli não retornou uma resposta final (pode ser incapaz de ler arquivos porque o sandbox local não está disponível). Marque &quot;Incluir arquivo atual&quot; e tente novamente.</translation>
    </message>
    <message>
        <source>Request hit a transient network/sign-in error; retrying once automatically in %1 seconds: %2</source>
        <translation>A requisição encontrou um erro temporário de rede/login; nova tentativa automática em %1 segundos: %2</translation>
    </message>
    <message>
        <source>This round was interrupted by a timeout; resuming the traecli session automatically in %1 seconds (%2)</source>
        <translation>Esta rodada foi interrompida por tempo esgotado; a sessão traecli será retomada automaticamente em %1 segundos (%2)</translation>
    </message>
    <message>
        <source>Execution timed out (over %1 seconds accumulated outside tool execution; last event: %2)</source>
        <translation>Tempo de execução esgotado (mais de %1 segundos acumulados fora da execução de ferramentas; último evento: %2)</translation>
    </message>
    <message>
        <source>None</source>
        <translation>Nenhum</translation>
    </message>
    <message>
        <source>; already auto-resumed once, not resuming again</source>
        <translation>; já retomado automaticamente uma vez; não será retomado novamente</translation>
    </message>
    <message>
        <source>Execution timed out (no output for over %1 seconds; last event: %2; unfinished tools: %3; %4 seconds elapsed this round)</source>
        <translation>Tempo de execução esgotado (sem saída por mais de %1 segundos; último evento: %2; ferramentas inacabadas: %3; %4 segundos decorridos nesta rodada)</translation>
    </message>
    <message>
        <source>Session established</source>
        <translation>Sessão estabelecida</translation>
    </message>
    <message>
        <source>Usage record received</source>
        <translation>Registro de uso recebido</translation>
    </message>
    <message>
        <source>This turn completed</source>
        <translation>Esta rodada foi concluída</translation>
    </message>
    <message>
        <source>This turn failed</source>
        <translation>Esta rodada falhou</translation>
    </message>
    <message>
        <source>Started running a command</source>
        <translation>Iniciando execução de comando</translation>
    </message>
    <message>
        <source>Command completed</source>
        <translation>Comando concluído</translation>
    </message>
    <message>
        <source>Started modifying files</source>
        <translation>Iniciando modificação de arquivos</translation>
    </message>
    <message>
        <source>File changes completed</source>
        <translation>Alterações em arquivos concluídas</translation>
    </message>
    <message>
        <source>Reply received</source>
        <translation>Resposta recebida</translation>
    </message>
    <message>
        <source>Model is thinking</source>
        <translation>O modelo está pensando</translation>
    </message>
    <message>
        <source>Background task notification</source>
        <translation>Notificação de tarefa em segundo plano</translation>
    </message>
    <message>
        <source>Consumed tokens %1 (input %2 / output %3) · %4 model calls · %5 tools · %6 seconds elapsed</source>
        <translation>Tokens consumidos %1 (entrada %2 / saída %3) · %4 chamadas ao modelo · %5 ferramentas · %6 segundos decorridos</translation>
    </message>
    <message>
        <source>%1 consecutive tool calls without any file change; if this turn times out, it will not auto-resume</source>
        <translation>%1 chamadas consecutivas a ferramentas sem alterar nenhum arquivo; se esta rodada expirar, não será retomada automaticamente</translation>
    </message>
    <message>
        <source>%1 consecutive tool calls with no file changes; treating this as spinning in place and not auto-resuming (to avoid burning more tokens)</source>
        <translation>%1 chamadas consecutivas a ferramentas sem nenhuma alteração em arquivos; tratado como repetição sem avanço e não será retomado automaticamente (para não consumir mais tokens)</translation>
    </message>
    <message>
        <source>Execution timed out (over %1 seconds accumulated outside tool execution; last event: %2; %3)</source>
        <translation>Tempo de execução esgotado (mais de %1 segundos acumulados fora da execução de ferramentas; último evento: %2; %3)</translation>
    </message>
    <message>
        <source>. Send &quot;Continue&quot; to keep going</source>
        <translation>. Envie &quot;Continuar&quot; para prosseguir</translation>
    </message>
    <message>
        <source>Execution timed out (no output for over %1 seconds; last event: %2; unfinished tools: %3; %4 seconds elapsed this round; %5)</source>
        <translation>Tempo de execução esgotado (sem saída por mais de %1 segundos; último evento: %2; ferramentas inacabadas: %3; %4 segundos decorridos nesta rodada; %5)</translation>
    </message>
    <message>
        <source>Tool execution timed out (no completion event after over %1 seconds; last event: %2; %3)</source>
        <translation>Tempo de execução da ferramenta esgotado (sem evento de conclusão após mais de %1 segundos; último evento: %2; %3)</translation>
    </message>
</context>
<context>
    <name>HexEditor</name>
    <message>
        <source>Cannot open file: </source>
        <translation>Não foi possível abrir o arquivo: </translation>
    </message>
    <message>
        <source>File has no associated path</source>
        <translation>O arquivo ainda não tem um caminho associado</translation>
    </message>
    <message>
        <source>Cannot write file: </source>
        <translation>Não foi possível gravar o arquivo: </translation>
    </message>
</context>
<context>
    <name>HttpStreamTransport</name>
    <message>
        <source>Canceled: the certificate fingerprint of the first connection was not trusted, so the request was not sent.</source>
        <translation>Cancelado: a impressão digital do certificado da primeira conexão não foi confiável, portanto a solicitação não foi enviada.</translation>
    </message>
    <message>
        <source>Aborted: the certificate fingerprint was not updated, so this request was not sent.</source>
        <translation>Abortado: a impressão digital do certificado não foi atualizada, portanto esta solicitação não foi enviada.</translation>
    </message>
    <message>
        <source>Request failed (%1); retrying in %2 s (attempt %3/%4)</source>
        <translation>Solicitação falhou (%1); tentando novamente em %2 s (tentativa %3/%4)</translation>
    </message>
    <message>
        <source>Connection idle timeout (no data for over %1 s)</source>
        <translation>Tempo limite de ociosidade da conexão (sem dados por mais de %1 s)</translation>
    </message>
    <message>
        <source>Failed to parse the response</source>
        <translation>Falha ao analisar a resposta</translation>
    </message>
    <message>
        <source>The response contains no usable content</source>
        <translation>A resposta não contém conteúdo utilizável</translation>
    </message>
    <message>
        <source>Response too large (over %1 MB), aborted</source>
        <translation>Resposta muito grande (mais de %1 MB), abortada</translation>
    </message>
    <message>
        <source>The API returned an unknown error</source>
        <translation>A API retornou um erro desconhecido</translation>
    </message>
</context>
<context>
    <name>IndexBuilder</name>
    <message>
        <source>Cannot read index file: </source>
        <translation>Não foi possível ler o arquivo de índice: </translation>
    </message>
    <message>
        <source>Cannot write index file: </source>
        <translation>Não foi possível gravar o arquivo de índice: </translation>
    </message>
    <message>
        <source>Failed to write index file: </source>
        <translation>Falha ao gravar o arquivo de índice: </translation>
    </message>
</context>
<context>
    <name>LspClient</name>
    <message>
        <source>No LSP server program configured</source>
        <translation>Nenhum programa de servidor LSP configurado</translation>
    </message>
    <message>
        <source>Failed to start the LSP server: %1</source>
        <translation>Falha ao iniciar o servidor LSP: %1</translation>
    </message>
    <message>
        <source>The LSP server exited</source>
        <translation>O servidor LSP foi encerrado</translation>
    </message>
    <message>
        <source>The LSP server exited unexpectedly (code=%1)</source>
        <translation>O servidor LSP encerrou inesperadamente (code=%1)</translation>
    </message>
    <message>
        <source>LSP initialization timed out</source>
        <translation>Tempo de inicialização do LSP esgotado</translation>
    </message>
    <message>
        <source>The LSP server stopped</source>
        <translation>O servidor LSP foi parado</translation>
    </message>
    <message>
        <source>LSP initialization failed: %1</source>
        <translation>Falha na inicialização do LSP: %1</translation>
    </message>
</context>
<context>
    <name>LspManager</name>
    <message>
        <source>clangd not found; C/C++ diagnostics are disabled</source>
        <translation>clangd não encontrado; os diagnósticos de C/C++ estão desativados</translation>
    </message>
    <message>
        <source>clangd ready (diagnostics/hover/completion/rename)</source>
        <translation>clangd pronto (diagnósticos/sobreposição/conclusão/renomeação)</translation>
    </message>
    <message>
        <source>Failed to start clangd: %1</source>
        <translation>Falha ao iniciar o clangd: %1</translation>
    </message>
</context>
<context>
    <name>MainWindow</name>
    <message>
        <source>Directory</source>
        <translation>Diretório</translation>
    </message>
    <message>
        <source>Close File</source>
        <translation>Fechar arquivo</translation>
    </message>
    <message>
        <source>Filter symbols (by name)</source>
        <translation>Filtrar símbolos (por nome)</translation>
    </message>
    <message>
        <source>Filter file names (e.g. *.java)</source>
        <translation>Filtrar nomes de arquivo (ex.: *.java)</translation>
    </message>
    <message>
        <source>Name</source>
        <translation>Nome</translation>
    </message>
    <message>
        <source>Type</source>
        <translation>Tipo</translation>
    </message>
    <message>
        <source>Line</source>
        <translation>Linha</translation>
    </message>
    <message>
        <source>Files</source>
        <translation>Arquivos</translation>
    </message>
    <message>
        <source>Content</source>
        <translation>Conteúdo</translation>
    </message>
    <message>
        <source>Symbols</source>
        <translation>Símbolos</translation>
    </message>
    <message>
        <source>Files</source>
        <comment>file list tab</comment>
        <translation>Arquivos</translation>
    </message>
    <message>
        <source>Current File Symbols</source>
        <translation>Símbolos do arquivo atual</translation>
    </message>
    <message>
        <source>Search Results</source>
        <translation>Resultados da pesquisa</translation>
    </message>
    <message>
        <source>TLS certificate fingerprint changed</source>
        <translation>A impressão digital do certificado TLS mudou</translation>
    </message>
    <message>
        <source>The public key fingerprint of the certificate presented in the TLS handshake with %1 does not match the saved value; the request was aborted before the API key and source code were sent.

This may be a server-certificate renewal or a CDN node switch, but it may also mean the connection is being replaced by an intermediate gateway. Assess the risk before deciding whether to update the fingerprint.</source>
        <translation>A impressão digital da chave pública do certificado apresentado no handshake TLS com %1 não corresponde ao valor salvo; a solicitação foi abortada antes de a chave de API e o código-fonte serem enviados.

Isso pode ser uma renovação de certificado do servidor ou uma mudança de nó CDN, mas também pode significar que a conexão está sendo substituída por um gateway intermediário. Avalie o risco antes de decidir se atualiza a impressão digital.</translation>
    </message>
    <message>
        <source>Review differences and decide…</source>
        <translation>Revisar diferenças e decidir…</translation>
    </message>
    <message>
        <source>Abort (recommended)</source>
        <translation>Abortar (recomendado)</translation>
    </message>
    <message>
        <source>Certificate fingerprint updated</source>
        <translation>Impressão digital do certificado atualizada</translation>
    </message>
    <message>
        <source>Saved the fingerprint of this certificate; retrying the request.</source>
        <translation>A impressão digital deste certificado foi salva; tentando a solicitação novamente.</translation>
    </message>
    <message>
        <source>The AI asks to apply the changes staged in this turn:

%1</source>
        <translation>A IA solicita a aplicação das alterações preparadas nesta rodada:

%1</translation>
    </message>
    <message>
        <source>

Model note: %1</source>
        <translation>Nota do modelo: %1</translation>
    </message>
    <message>
        <source>

Once confirmed, the changes are written to disk immediately and the AI can keep building or testing within the same answer.</source>
        <translation>

Após a confirmação, as alterações são gravadas no disco imediatamente e a IA pode continuar compilando ou testando na mesma resposta.</translation>
    </message>
    <message>
        <source>Apply AI changes</source>
        <translation>Aplicar alterações da IA</translation>
    </message>
    <message>
        <source>This answer has reached its call budget: %1.

</source>
        <translation>Esta resposta atingiu o orçamento de chamadas: %1.

</translation>
    </message>
    <message>
        <source>%1 rounds of tool calls have been made, with %2 input tokens in total.

</source>
        <translation>%1 rodadas de chamadas de ferramenta foram feitas, com %2 tokens de entrada no total.

</translation>
    </message>
    <message>
        <source>Budget extensions: %1/%2 used, %3 remaining.

</source>
        <translation>Extensões de orçamento: %1/%2 usadas, %3 restantes.

</translation>
    </message>
    <message>
        <source>The recommended number of budget extensions (%1) has been exceeded. Continuing will still extend the budget, but the cost will rise noticeably; the decision is yours.

</source>
        <translation>O número recomendado de extensões do orçamento (%1) foi excedido. Continuar ainda estenderá o orçamento, mas o custo aumentará bastante; a decisão é sua.

</translation>
    </message>
    <message>
        <source>&quot;Continue&quot; adds budget and keeps going; &quot;Stop and summarize&quot; makes the model wrap up with the results it already has.</source>
        <translation>&quot;Continuar&quot; adiciona orçamento e segue em frente; &quot;Parar e resumir&quot; faz o modelo finalizar a resposta com os resultados que já tem.</translation>
    </message>
    <message>
        <source>The AI call budget has been reached</source>
        <translation>O orçamento de chamadas da IA foi atingido</translation>
    </message>
    <message>
        <source>Continue</source>
        <translation>Continuar</translation>
    </message>
    <message>
        <source>Continue (beyond recommended extensions)</source>
        <translation>Continuar (além das extensões recomendadas)</translation>
    </message>
    <message>
        <source>Stop and summarize</source>
        <translation>Parar e resumir</translation>
    </message>
    <message>
        <source>AI Assistant</source>
        <translation>Assistente de IA</translation>
    </message>
    <message>
        <source>Panels</source>
        <translation>Painéis</translation>
    </message>
    <message>
        <source>&amp;File</source>
        <translation>&amp;Arquivo</translation>
    </message>
    <message>
        <source>Open Directory...</source>
        <translation>Abrir diretório...</translation>
    </message>
    <message>
        <source>Recent Directories</source>
        <translation>Diretórios recentes</translation>
    </message>
    <message>
        <source>Open File...</source>
        <translation>Abrir arquivo...</translation>
    </message>
    <message>
        <source>Close Directory</source>
        <translation>Fechar diretório</translation>
    </message>
    <message>
        <source>Save File</source>
        <translation>Salvar arquivo</translation>
    </message>
    <message>
        <source>Exit</source>
        <translation>Sair</translation>
    </message>
    <message>
        <source>&amp;Index</source>
        <translation>Índice(&amp;I)</translation>
    </message>
    <message>
        <source>Reindex Current File</source>
        <translation>Reindexar arquivo atual</translation>
    </message>
    <message>
        <source>Rebuild Index</source>
        <translation>Reconstruir índice</translation>
    </message>
    <message>
        <source>&amp;Language</source>
        <translation>Idioma(&amp;L)</translation>
    </message>
    <message>
        <source>Simplified Chinese</source>
        <translation>Chinês simplificado</translation>
    </message>
    <message>
        <source>English</source>
        <translation>Inglês</translation>
    </message>
    <message>
        <source>Español</source>
        <translation>Espanhol</translation>
    </message>
    <message>
        <source>Português</source>
        <translation>Português</translation>
    </message>
    <message>
        <source>AI(&amp;A)</source>
        <translation>&amp;IA</translation>
    </message>
    <message>
        <source>Explain selected code</source>
        <translation>Explicar o código selecionado</translation>
    </message>
    <message>
        <source>Edit history...</source>
        <translation>Histórico de edições...</translation>
    </message>
    <message>
        <source>Custom commands</source>
        <translation>Comandos personalizados</translation>
    </message>
    <message>
        <source>Roll back to checkpoint...</source>
        <translation>Reverter para ponto de verificação...</translation>
    </message>
    <message>
        <source>Resume unfinished run...</source>
        <translation>Retomar execução pendente...</translation>
    </message>
    <message>
        <source>AI Settings...</source>
        <translation>Configurações de IA...</translation>
    </message>
    <message>
        <source>AI Model Settings...</source>
        <translation>Configurações de modelos de IA...</translation>
    </message>
    <message>
        <source>Command allow list...</source>
        <translation>Lista de comandos permitidos...</translation>
    </message>
    <message>
        <source>Verify changes (build / test)</source>
        <translation>Verificar alterações (compilar / testar)</translation>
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
        <translation>API compatível com OpenAI</translation>
    </message>
    <message>
        <source>tokens %1 (input %2 / output %3)</source>
        <translation>tokens %1 (entrada %2 / saída %3)</translation>
    </message>
    <message>
        <source>tokens not reported</source>
        <translation>tokens não informados</translation>
    </message>
    <message>
        <source>This turn: %1 · %2 tool calls</source>
        <translation>Esta rodada: %1 · %2 chamadas de ferramenta</translation>
    </message>
    <message>
        <source> · %1 rounds</source>
        <translation> · %1 rodadas</translation>
    </message>
    <message>
        <source>(average input per round %1)</source>
        <translation>(entrada média por rodada %1)</translation>
    </message>
    <message>
        <source> · %1 s active</source>
        <translation> · %1 s ativos</translation>
    </message>
    <message>
        <source> · including %1 s waiting for confirmations</source>
        <translation> · incluindo %1 s de espera por confirmações</translation>
    </message>
    <message>
        <source> · Cache hits %1 (%2%)</source>
        <translation> · Acertos de cache %1 (%2%)</translation>
    </message>
    <message>
        <source> · Estimated cost ¥%1</source>
        <translation> · Custo estimado ¥%1</translation>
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
        <translation>Hoje: entrada %1</translation>
    </message>
    <message>
        <source> / %1</source>
        <translation> / %1</translation>
    </message>
    <message>
        <source> · Active %1</source>
        <translation> · Ativo %1</translation>
    </message>
    <message>
        <source>Request completed · this round took %1</source>
        <translation>Solicitação concluída · esta rodada levou %1</translation>
    </message>
    <message>
        <source>Re-read %1 KB</source>
        <translation>Relido %1 KB</translation>
    </message>
    <message>
        <source>Repeated calls %1 times (%2 KB)</source>
        <translation>Chamadas repetidas %1 vezes (%2 KB)</translation>
    </message>
    <message>
        <source>Command output %1 KB</source>
        <translation>Saída do comando %1 KB</translation>
    </message>
    <message>
        <source>%1 files changed on disk externally</source>
        <translation>%1 arquivos alterados externamente no disco</translation>
    </message>
    <message>
        <source>Syntax checks %1 (failed %2, fixed in round %3)</source>
        <translation>Verificações de sintaxe %1 (falhas %2, corrigidas na rodada %3)</translation>
    </message>
    <message>
        <source>Needs confirmation %1 times</source>
        <translation>Requer confirmação %1 vezes</translation>
    </message>
    <message>
        <source>Cost summary for this round: %1</source>
        <translation>Resumo de custo desta rodada: %1</translation>
    </message>
    <message>
        <source>Input per round: %1 (peak %2 tokens)</source>
        <translation>Entrada por rodada: %1 (pico %2 tokens)</translation>
    </message>
    <message>
        <source>Cache hit per round: %1%</source>
        <translation>Acertos de cache por rodada: %1%</translation>
    </message>
    <message>
        <source> (round %1 dropped %2 percentage points; history compaction likely broke the prefix cache)</source>
        <translation> (a rodada %1 caiu %2 pontos percentuais; a compactação do histórico provavelmente quebrou o cache de prefixo)</translation>
    </message>
    <message>
        <source>Run suspended</source>
        <translation>Execução suspensa</translation>
    </message>
    <message>
        <source>This answer reached the run limit and progress has been saved.
Continue the unfinished part now?</source>
        <translation>Esta resposta atingiu o limite de execução e o progresso foi salvo.
Continuar agora a parte pendente?</translation>
    </message>
    <message>
        <source>Failed: </source>
        <translation>Falha: </translation>
    </message>
    <message>
        <source>&amp;View</source>
        <translation>Exibir(&amp;V)</translation>
    </message>
    <message>
        <source>Word Wrap</source>
        <translation>Quebra automática de linha</translation>
    </message>
    <message>
        <source>Toolbar</source>
        <translation>Barra de ferramentas</translation>
    </message>
    <message>
        <source>Back (Alt+←)</source>
        <translation>Voltar(Alt+←)</translation>
    </message>
    <message>
        <source>Forward (Alt+→)</source>
        <translation>Avançar(Alt+→)</translation>
    </message>
    <message>
        <source>Search text</source>
        <translation>Pesquisar texto</translation>
    </message>
    <message>
        <source>Current File</source>
        <translation>Arquivo atual</translation>
    </message>
    <message>
        <source>Current Subdirectory</source>
        <translation>Subdiretório atual</translation>
    </message>
    <message>
        <source>All Files</source>
        <translation>Todos os arquivos</translation>
    </message>
    <message>
        <source>Case Sensitive</source>
        <translation>Diferenciar maiúsculas e minúsculas</translation>
    </message>
    <message>
        <source>Whole Word</source>
        <translation>Palavra inteira</translation>
    </message>
    <message>
        <source>Auto-save Workspace</source>
        <translation>Salvar espaço de trabalho automaticamente</translation>
    </message>
    <message>
        <source>When enabled, the last used directory is reopened automatically on next launch, along with its open files and cursor positions.</source>
        <translation>Quando ativado, o último diretório usado é reaberto automaticamente na próxima inicialização, juntamente com seus arquivos abertos e posições do cursor.</translation>
    </message>
    <message>
        <source>Search (F3)</source>
        <translation>Pesquisar(F3)</translation>
    </message>
    <message>
        <source>Previous (F4)</source>
        <translation>Anterior (F4)</translation>
    </message>
    <message>
        <source>Find (Ctrl+F)</source>
        <translation>Localizar (Ctrl+F)</translation>
    </message>
    <message>
        <source>Replace</source>
        <translation>Substituir</translation>
    </message>
    <message>
        <source>Find and replace (Ctrl+H)</source>
        <translation>Localizar e substituir (Ctrl+H)</translation>
    </message>
    <message>
        <source>Go To (F5)</source>
        <translation>Ir para(F5)</translation>
    </message>
    <message>
        <source>Wrap long lines to the window width in the text editor (Alt+Z)</source>
        <translation>Quebra linhas longas na largura da janela no editor de texto (Alt+Z)</translation>
    </message>
    <message>
        <source>HEX(F10)</source>
        <translation>HEX(F10)</translation>
    </message>
    <message>
        <source>Actual Pixels(F9)</source>
        <translation>Pixels reais(F9)</translation>
    </message>
    <message>
        <source>Browser (F11)</source>
        <translation>Navegador (F11)</translation>
    </message>
    <message>
        <source>Open the current HTML file in an external browser (F11)</source>
        <translation>Abrir o arquivo HTML atual em um navegador externo (F11)</translation>
    </message>
    <message>
        <source>Format Code (F6)</source>
        <translation>Formatar código(F6)</translation>
    </message>
    <message>
        <source>astyle not found; click to see installation instructions</source>
        <translation>astyle não encontrado; clique para ver as instruções de instalação</translation>
    </message>
    <message>
        <source>Format the current code with astyle: %1</source>
        <translation>Formatar o código atual com astyle: %1</translation>
    </message>
    <message>
        <source>Indexing %v / %m files</source>
        <translation>Indexando %v / %m arquivos</translation>
    </message>
    <message>
        <source>The last used directory no longer exists: %1</source>
        <translation>O último diretório usado não existe mais: %1</translation>
    </message>
    <message>
        <source>clangd is not ready; cannot rename the symbol</source>
        <translation>clangd não está pronto; não é possível renomear o símbolo</translation>
    </message>
    <message>
        <source>Rename symbol</source>
        <translation>Renomear símbolo</translation>
    </message>
    <message>
        <source>Rename &quot;%1&quot; to:</source>
        <translation>Renomear «%1» para:</translation>
    </message>
    <message>
        <source>clangd returned no applicable rename result</source>
        <translation>clangd não retornou nenhum resultado de renomeação aplicável</translation>
    </message>
    <message>
        <source>Confirm rename</source>
        <translation>Confirmar renomeação</translation>
    </message>
    <message>
        <source>Rename symbol &quot;%1&quot; to &quot;%2&quot;; this affects %3 files and %4 edits.
Confirm to write to disk immediately; Ctrl+Z can undo per file.</source>
        <translation>Renomear o símbolo «%1» para «%2»; isso afeta %3 arquivos e %4 edições.
Ao confirmar, grava imediatamente no disco; Ctrl+Z pode desfazer por arquivo.</translation>
    </message>
    <message>
        <source>Renamed &quot;%1&quot; -&gt; &quot;%2&quot;; updated %3 files</source>
        <translation>Renomeado «%1» → «%2»; %3 arquivos atualizados</translation>
    </message>
    <message>
        <source>Failed to rename some files</source>
        <translation>Falha ao renomear alguns arquivos</translation>
    </message>
    <message>
        <source>Select some code in the editor first</source>
        <translation>Selecione algum código no editor primeiro</translation>
    </message>
    <message>
        <source>Please explain what this code does.</source>
        <translation>Explique o que este código faz.</translation>
    </message>
    <message>
        <source>&quot;%1&quot; login; echo; echo &quot;Press Enter to close this window once you are logged in&quot;; read</source>
        <translation>&quot;%1&quot; login; echo; echo &quot;Pressione Enter para fechar esta janela depois de entrar&quot;; read</translation>
    </message>
    <message>
        <source>AI Sign-in</source>
        <translation>Entrada na IA</translation>
    </message>
    <message>
        <source>Command %1 was not found. Check the command in AI Settings or switch to another backend.</source>
        <translation>O comando %1 não foi encontrado. Verifique o comando em Configurações de IA ou mude para outro backend.</translation>
    </message>
    <message>
        <source>Checking AI sign-in status…</source>
        <translation>Verificando o status de autenticação da IA…</translation>
    </message>
    <message>
        <source>traecli is not signed in, so the AI request cannot be sent.</source>
        <translation>O traecli não está autenticado, portanto a solicitação de IA não pode ser enviada.</translation>
    </message>
    <message>
        <source>Click &quot;Sign in&quot; to open a terminal running traecli login; resend your question after signing in.</source>
        <translation>Clique em &quot;Entrar&quot; para abrir um terminal executando traecli login; reenvie sua pergunta após entrar.</translation>
    </message>
    <message>
        <source>Sign in</source>
        <translation>Entrar</translation>
    </message>
    <message>
        <source>Cancel</source>
        <translation>Cancelar</translation>
    </message>
    <message>
        <source>Could not open a terminal automatically. Run manually: %1 login</source>
        <translation>Não foi possível abrir um terminal automaticamente. Execute manualmente: %1 login</translation>
    </message>
    <message>
        <source>Sign-in terminal opened. Complete the sign-in, then resend your question.</source>
        <translation>Terminal de entrada aberto. Conclua a autenticação e, em seguida, reenvie sua pergunta.</translation>
    </message>
    <message>
        <source>(Put .md files in .handhammer/commands/)</source>
        <translation>(Coloque arquivos .md em .handhammer/commands/)</translation>
    </message>
    <message>
        <source>The previous request is still running</source>
        <translation>A solicitação anterior ainda está em andamento</translation>
    </message>
    <message>
        <source>Please enter a question</source>
        <translation>Digite uma pergunta</translation>
    </message>
    <message>
        <source>Expanded custom command /%1</source>
        <translation>Comando personalizado expandido /%1</translation>
    </message>
    <message>
        <source>Preparing the request…</source>
        <translation>Preparando a solicitação…</translation>
    </message>
    <message>
        <source>Canceled</source>
        <translation>Cancelado</translation>
    </message>
    <message>
        <source>%1 unfinished AI run(s) can be resumed from &quot;AI → Resume unfinished run&quot;</source>
        <translation>Há %1 execuções de IA pendentes; você pode retomá-las em «AI → Retomar execução pendente»</translation>
    </message>
    <message>
        <source>Open a project directory first</source>
        <translation>Abra primeiro um diretório de projeto</translation>
    </message>
    <message>
        <source>Resume unfinished run</source>
        <translation>Retomar execução pendente</translation>
    </message>
    <message>
        <source>Failed to read the run record: %1</source>
        <translation>Falha ao ler o registro de execução: %1</translation>
    </message>
    <message>
        <source>There is no resumable AI run in this project.</source>
        <translation>Não há nenhuma execução de IA retomável neste projeto.</translation>
    </message>
    <message>
        <source>Updated</source>
        <translation>Atualizado</translation>
    </message>
    <message>
        <source>Status</source>
        <translation>Status</translation>
    </message>
    <message>
        <source>Rounds</source>
        <translation>Rodadas</translation>
    </message>
    <message>
        <source>Suspend reason</source>
        <translation>Motivo da suspensão</translation>
    </message>
    <message>
        <source>Run</source>
        <translation>Execução</translation>
    </message>
    <message>
        <source>Interrupted</source>
        <translation>Interrompida</translation>
    </message>
    <message>
        <source>Suspended</source>
        <translation>Suspensa</translation>
    </message>
    <message>
        <source>Resume run</source>
        <translation>Retomar execução</translation>
    </message>
    <message>
        <source>This run has already finished; there is nothing to resume.</source>
        <translation>Esta execução já terminou; não há nada para retomar.</translation>
    </message>
    <message>
        <source>This run was produced by the &quot;%1&quot; backend and cannot be resumed from the snapshot. Switch back to that backend and run it again.</source>
        <translation>Esta execução foi produzida pelo backend «%1» e não pode ser retomada a partir do snapshot. Volte a esse backend e execute novamente.</translation>
    </message>
    <message>
        <source>This run was produced by an API model. Continuing will switch the AI backend to &quot;OpenAI-compatible API&quot; and resume with the saved model configuration.

Continue?</source>
        <translation>Esta execução foi produzida por um modelo de API. Ao continuar, o backend de IA será alterado para «API compatível com OpenAI» e a execução será retomada com a configuração de modelo salva.

Continuar?</translation>
    </message>
    <message>
        <source>Resume run %1 (%2)</source>
        <translation>Retomar execução %1 (%2)</translation>
    </message>
    <message>
        <source>Resume failed: %1</source>
        <translation>Falha ao retomar: %1</translation>
    </message>
    <message>
        <source>AI settings saved</source>
        <translation>Configurações de IA salvas</translation>
    </message>
    <message>
        <source>AI model settings saved</source>
        <translation>Configurações de modelos de IA salvas</translation>
    </message>
    <message>
        <source>The context window may be set too large</source>
        <translation>A janela de contexto pode estar grande demais</translation>
    </message>
    <message>
        <source>The server reported that the context exceeds the window, but the configured window is %1 tokens and this request is locally estimated at about %2 tokens.

Change the context window of &quot;%3&quot; to %4 tokens?

This only affects that model; you can still adjust it later in &quot;AI Model Settings&quot;.</source>
        <translation>O servidor informou que o contexto excede a janela, mas a janela configurada é de %1 tokens e esta solicitação é estimada localmente em cerca de %2 tokens.

Alterar a janela de contexto de «%3» para %4 tokens?

Afeta apenas esse modelo; depois você ainda pode ajustá-la manualmente em «Configurações de modelos de IA».</translation>
    </message>
    <message>
        <source>Adjust window</source>
        <translation>Ajustar janela</translation>
    </message>
    <message>
        <source>Keep as is</source>
        <translation>Manter como está</translation>
    </message>
    <message>
        <source>Set the context window of &quot;%1&quot; to %2 tokens</source>
        <translation>A janela de contexto de «%1» foi ajustada para %2 tokens</translation>
    </message>
    <message>
        <source>Unnamed model</source>
        <translation>Modelo sem nome</translation>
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
        <translation>Comando externo (não configurado)</translation>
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
        <translation>Alterar backend da IA</translation>
    </message>
    <message>
        <source>This session has already sent requests. After switching, subsequent requests in this session will use the new AI backend or model; accumulated tool state and cost statistics may no longer match.</source>
        <translation>Esta sessão já enviou solicitações. Após a alteração, as próximas solicitações desta sessão usarão o novo backend ou modelo de IA; o estado das ferramentas e as estatísticas de custo acumuladas podem deixar de corresponder.</translation>
    </message>
    <message>
        <source>From: %1; to: %2</source>
        <translation>De: %1; para: %2</translation>
    </message>
    <message>
        <source>Switch</source>
        <translation>Alterar</translation>
    </message>
    <message>
        <source>New session and switch</source>
        <translation>Nova sessão e alterar</translation>
    </message>
    <message>
        <source>Don&apos;t ask again</source>
        <translation>Não perguntar novamente</translation>
    </message>
    <message>
        <source>AI backend: %1</source>
        <translation>Backend da IA: %1</translation>
    </message>
    <message>
        <source>AI backend switched: %1 → %2</source>
        <translation>Backend da IA alterada: %1 → %2</translation>
    </message>
    <message>
        <source>Switched AI backend: %1</source>
        <translation>Backend de IA alterado: %1</translation>
    </message>
    <message>
        <source>Switched model: %1</source>
        <translation>Modelo alterado: %1</translation>
    </message>
    <message>
        <source>AI backend switched to: API model</source>
        <translation>Backend da IA alterada para: modelo de API</translation>
    </message>
    <message>
        <source>AI backend switched to: TRAE CLI</source>
        <translation>Backend da IA alterada para: TRAE CLI</translation>
    </message>
    <message>
        <source>TRAE CLI model: default</source>
        <translation>Modelo do TRAE CLI: padrão</translation>
    </message>
    <message>
        <source>TRAE CLI model: %1</source>
        <translation>Modelo do TRAE CLI: %1</translation>
    </message>
    <message>
        <source>traecli permission: read-only</source>
        <translation>Permissão do traecli: somente leitura</translation>
    </message>
    <message>
        <source>traecli permission: full access (can read and modify files outside the project)</source>
        <translation>Permissão do traecli: acesso total (pode ler e modificar arquivos fora do projeto)</translation>
    </message>
    <message>
        <source>traecli permission: workspace writable</source>
        <translation>Permissão do traecli: gravação no espaço de trabalho</translation>
    </message>
    <message>
        <source>Cannot create directory: %1</source>
        <translation>Não é possível criar o diretório: %1</translation>
    </message>
    <message>
        <source>Cannot read file: %1 (%2)</source>
        <translation>Não é possível ler o arquivo: %1 (%2)</translation>
    </message>
    <message>
        <source>Command allow list</source>
        <translation>Lista de comandos permitidos</translation>
    </message>
    <message>
        <source>Open a project directory first: the allow list is stored per project, and no command is allowed automatically while no project is open.</source>
        <translation>Abra primeiro um diretório de projeto: a lista de permissão é armazenada por projeto e nenhum comando é permitido automaticamente enquanto nenhum projeto estiver aberto.</translation>
    </message>
    <message>
        <source>Verify changes</source>
        <translation>Verificar alterações</translation>
    </message>
    <message>
        <source>Open a project directory first.</source>
        <translation>Abra primeiro um diretório de projeto.</translation>
    </message>
    <message>
        <source>No CMake build directory was found. Configure it once first, for example:
cmake -B build</source>
        <translation>Nenhum diretório de compilação CMake foi encontrado. Configure-o uma vez primeiro, por exemplo:
cmake -B build</translation>
    </message>
    <message>
        <source>The current project is not a CMake project, so it cannot be built or tested yet.</source>
        <translation>O projeto atual não é um projeto CMake, portanto ainda não pode ser compilado ou testado.</translation>
    </message>
    <message>
        <source>
== Verification failed ==</source>
        <translation>
== Verificação falhou ==</translation>
    </message>
    <message>
        <source>
== Verification passed ==</source>
        <translation>
== Verificação passou ==</translation>
    </message>
    <message>
        <source>Verification failed</source>
        <translation>Verificação falhou</translation>
    </message>
    <message>
        <source>Verification passed</source>
        <translation>Verificação passou</translation>
    </message>
    <message>
        <source>
$ %1    (working directory: %2)</source>
        <translation>
$ %1    (diretório de trabalho: %2)</translation>
    </message>
    <message>
        <source>== Exit code 0 ==</source>
        <translation>== Código de saída 0 ==</translation>
    </message>
    <message>
        <source>== Failed (exit code %1) ==</source>
        <translation>== Falhou (código de saída %1) ==</translation>
    </message>
    <message>
        <source>== Cannot start: %1 ==</source>
        <translation>== Não foi possível iniciar: %1 ==</translation>
    </message>
    <message>
        <source>Roll back to checkpoint</source>
        <translation>Reverter para ponto de verificação</translation>
    </message>
    <message>
        <source>The current project directory is unavailable; workspace checkpoints cannot be used.</source>
        <translation>O diretório do projeto atual não está disponível; pontos de verificação do espaço de trabalho não podem ser usados.</translation>
    </message>
    <message>
        <source>No workspace checkpoints yet.
One is created automatically before each AI request.</source>
        <translation>Ainda não há pontos de verificação do workspace.
Um é criado automaticamente antes de cada solicitação de IA.</translation>
    </message>
    <message>
        <source>Failed to read checkpoints:
%1</source>
        <translation>Falha ao ler os pontos de verificação:
%1</translation>
    </message>
    <message>
        <source>%1  %2  %3</source>
        <translation>%1  %2  %3</translation>
    </message>
    <message>
        <source>Choose a checkpoint to roll back to:
A safety snapshot of the current workspace is created first.</source>
        <translation>Escolha um ponto de verificação para reverter:
Antes de reverter, um snapshot de segurança do workspace atual é criado.</translation>
    </message>
    <message>
        <source>Checkpoint %1 no longer exists; cannot roll back.</source>
        <translation>O ponto de verificação %1 não existe mais; não é possível reverter.</translation>
    </message>
    <message>
        <source>Restore the workspace to checkpoint %1 (%2) and truncate the chat history to this request (keep the question and remove the answers after it).

Unsaved editor changes are not saved automatically; clean tabs will be reloaded after the rollback.
Continue?</source>
        <translation>Restaurar o espaço de trabalho para o ponto de verificação %1 (%2) e truncar o histórico do chat até esta solicitação (manter a pergunta e remover as respostas posteriores).

As alterações não salvas do editor não são salvas automaticamente; abas limpas serão recarregadas após a reversão.
Continuar?</translation>
    </message>
    <message>
        <source>The workspace will be restored to checkpoint %1 (%2).

Unsaved editor changes are not saved automatically; clean tabs that are open will be reloaded after the rollback.
Continue?</source>
        <translation>O workspace será restaurado para o ponto de verificação %1 (%2).

Alterações não salvas no editor não são salvas automaticamente; abas limpas abertas serão recarregadas após a reversão.
Continuar?</translation>
    </message>
    <message>
        <source>

For non-git projects, rolling back deletes files created after the snapshot (excluded directories such as .handhammer, build directories and node_modules are unaffected).</source>
        <translation>

Em projetos que não são git, a reversão exclui os arquivos criados após o snapshot (diretórios excluídos como .handhammer, diretórios de build e node_modules não são afetados).</translation>
    </message>
    <message>
        <source>Confirm rollback</source>
        <translation>Confirmar reversão</translation>
    </message>
    <message>
        <source>Pre-rollback safety snapshot</source>
        <translation>Snapshot de segurança antes da reversão</translation>
    </message>
    <message>
        <source>Failed to create the pre-rollback safety snapshot; rollback canceled:
%1</source>
        <translation>Falha ao criar o snapshot de segurança antes da reversão; reversão cancelada:
%1</translation>
    </message>
    <message>
        <source>Rollback failed (pre-rollback safety snapshot %1 was kept):
%2</source>
        <translation>Falha na reversão (o snapshot de segurança %1 foi mantido):
%2</translation>
    </message>
    <message>
        <source>Rolled back to checkpoint %1 (pre-rollback safety snapshot: %2; reloaded %3 files)</source>
        <translation>Revertido para o ponto de verificação %1 (snapshot de segurança: %2; %3 arquivos recarregados)</translation>
    </message>
    <message>
        <source>, and the chat history was truncated to this request</source>
        <translation>, e o histórico do chat foi truncado até esta solicitação</translation>
    </message>
    <message>
        <source>The file was modified by another program</source>
        <translation>O arquivo foi modificado por outro programa</translation>
    </message>
    <message>
        <source>The file &quot;%1&quot; was modified by another program after it was opened.

Reloading discards the unsaved changes in the current tab; Force overwrite writes the current tab&apos;s contents back to disk.</source>
        <translation>O arquivo &quot;%1&quot; foi modificado por outro programa após ser aberto.

Recarregar descarta as alterações não salvas da aba atual; Sobrescrever forçadamente grava o conteúdo da aba atual de volta no disco.</translation>
    </message>
    <message>
        <source>Reload</source>
        <translation>Recarregar</translation>
    </message>
    <message>
        <source>Force overwrite</source>
        <translation>Sobrescrever forçadamente</translation>
    </message>
    <message>
        <source>Reloaded: %1</source>
        <translation>Recarregado: %1</translation>
    </message>
    <message>
        <source>Saved: %1</source>
        <translation>Salvo: %1</translation>
    </message>
    <message>
        <source>Index Current File</source>
        <translation>Indexar arquivo atual</translation>
    </message>
    <message>
        <source>Not allowed to delete a file outside the current project: %1</source>
        <translation>Não é permitido excluir um arquivo fora do projeto atual: %1</translation>
    </message>
    <message>
        <source>Target is not a regular file; deletion cancelled: %1</source>
        <translation>O destino não é um arquivo regular; exclusão cancelada: %1</translation>
    </message>
    <message>
        <source>The file was modified externally after the last record: %1</source>
        <translation>O arquivo foi modificado externamente após o último registro: %1</translation>
    </message>
    <message>
        <source>Delete file</source>
        <translation>Excluir arquivo</translation>
    </message>
    <message>
        <source>The content of &quot;%1&quot; has been modified externally since the last record.
Deleting it will lose those changes. Delete anyway?</source>
        <translation>O conteúdo de &quot;%1&quot; foi modificado externamente desde o último registro.
Excluí-lo fará com que essas alterações sejam perdidas. Excluir mesmo assim?</translation>
    </message>
    <message>
        <source>Cannot delete file: %1</source>
        <translation>Não é possível excluir o arquivo: %1</translation>
    </message>
    <message>
        <source>Deleted the file created by AI: %1</source>
        <translation>Arquivo criado pela IA excluído: %1</translation>
    </message>
    <message>
        <source>Deleted file: %1</source>
        <translation>Arquivo excluído: %1</translation>
    </message>
    <message>
        <source>Open with System Program</source>
        <translation>Abrir com o programa do sistema</translation>
    </message>
    <message>
        <source>Open this file with the system default application</source>
        <translation>Abrir este arquivo com o aplicativo padrão do sistema</translation>
    </message>
    <message>
        <source>Update Index</source>
        <translation>Atualizar índice</translation>
    </message>
    <message>
        <source>Add to Index</source>
        <translation>Adicionar ao índice</translation>
    </message>
    <message>
        <source>Clear project index…</source>
        <translation>Limpar índice do projeto…</translation>
    </message>
    <message>
        <source>Delete the index file and clear symbol records; you can rebuild at any time</source>
        <translation>Excluir o arquivo de índice e limpar os registros de símbolos; você pode reconstruí-lo a qualquer momento</translation>
    </message>
    <message>
        <source>Remove This Directory&apos;s Index</source>
        <translation>Remover o índice deste diretório</translation>
    </message>
    <message>
        <source>Please open a directory first</source>
        <translation>Abra um diretório primeiro</translation>
    </message>
    <message>
        <source>There are no indexable source files in this directory.</source>
        <translation>Não há arquivos de código-fonte indexáveis neste diretório.</translation>
    </message>
    <message>
        <source>This directory has %1 source files, exceeding the per-operation limit of %2. Cannot add.
Please choose a smaller subdirectory.</source>
        <translation>Este diretório tem %1 arquivos de código-fonte, excedendo o limite por operação de %2. Não é possível adicionar.
Escolha um subdiretório menor.</translation>
    </message>
    <message>
        <source>Indexing canceled. Finished work has been saved; you can continue next time.</source>
        <translation>Indexação cancelada. O trabalho concluído foi salvo; você pode continuar na próxima vez.</translation>
    </message>
    <message>
        <source>Added to index: %1 files / %2 keywords</source>
        <translation>Adicionado ao índice: %1 arquivos / %2 palavras-chave</translation>
    </message>
    <message>
        <source>Merged the directory index left over from last time</source>
        <translation>O índice de diretório pendente da vez anterior foi mesclado</translation>
    </message>
    <message>
        <source>Index incomplete</source>
        <translation>Índice incompleto</translation>
    </message>
    <message>
        <source>Creating the index was not finished last time. Continue?</source>
        <translation>A criação do índice não foi concluída da última vez. Continuar?</translation>
    </message>
    <message>
        <source>Yes</source>
        <translation>Sim</translation>
    </message>
    <message>
        <source>No</source>
        <translation>Não</translation>
    </message>
    <message>
        <source>Discarded the incomplete index. You can rebuild it later.</source>
        <translation>O índice incompleto foi descartado. Você pode reconstruí-lo mais tarde.</translation>
    </message>
    <message>
        <source>Continuing indexing: %1 files already done</source>
        <translation>Continuando a indexação: %1 arquivos já concluídos</translation>
    </message>
    <message>
        <source>The project root index cannot be removed</source>
        <translation>O índice da raiz do projeto não pode ser removido</translation>
    </message>
    <message>
        <source>Removed index of directory: %1 (%2 files)</source>
        <translation>Índice do diretório removido: %1 (%2 arquivos)</translation>
    </message>
    <message>
        <source>This project has no index to clear</source>
        <translation>Este projeto não tem nenhum índice para limpar</translation>
    </message>
    <message>
        <source>Clear project index</source>
        <translation>Limpar índice do projeto</translation>
    </message>
    <message>
        <source>Clear the index for the current project?

This deletes the index file and %1 symbol records (across %2 files). You can rebuild it later with &quot;Rebuild index&quot;.</source>
        <translation>Limpar o índice do projeto atual?

Isso exclui o arquivo de índice e %1 registros de símbolos (em %2 arquivos). Você pode reconstruí-lo depois com «Reconstruir índice».</translation>
    </message>
    <message>
        <source>Failed to delete the index file: %1</source>
        <translation>Falha ao excluir o arquivo de índice: %1</translation>
    </message>
    <message>
        <source>Project index cleared (previously %1 symbols); use &quot;Rebuild index&quot; to restore it</source>
        <translation>Índice do projeto limpo (antes %1 símbolos); use «Reconstruir índice» para restaurá-lo</translation>
    </message>
    <message>
        <source>  [Indexed]</source>
        <translation>  [Indexado]</translation>
    </message>
    <message>
        <source>This directory is indexed; right-click to remove its index</source>
        <translation>Este diretório está indexado; clique com o botão direito para remover o índice</translation>
    </message>
    <message>
        <source>  [Partial index]</source>
        <translation>  [Índice parcial]</translation>
    </message>
    <message>
        <source>Only some of the subdirectories of this directory are indexed</source>
        <translation>Apenas alguns subdiretórios deste diretório estão indexados</translation>
    </message>
    <message>
        <source>Creating index</source>
        <translation>Criando índice</translation>
    </message>
    <message>
        <source>Creating index: %1</source>
        <translation>Criando índice: %1</translation>
    </message>
    <message>
        <source>Index created: %1</source>
        <translation>Índice criado: %1</translation>
    </message>
    <message>
        <source>Reindexed: %1</source>
        <translation>Reindexado: %1</translation>
    </message>
    <message>
        <source>Select Directory</source>
        <translation>Selecionar diretório</translation>
    </message>
    <message>
        <source>HandHammer — %1</source>
        <translation>HandHammer — %1</translation>
    </message>
    <message>
        <source>Opening directory, please wait...</source>
        <translation>Abrindo diretório, aguarde...</translation>
    </message>
    <message>
        <source>Opening</source>
        <translation>Abrindo</translation>
    </message>
    <message>
        <source>Opened directory: </source>
        <translation>Diretório aberto: </translation>
    </message>
    <message>
        <source>The index may be out of date</source>
        <translation>O índice pode estar desatualizado</translation>
    </message>
    <message>
        <source>%1 files modified</source>
        <translation>%1 arquivos modificados</translation>
    </message>
    <message>
        <source>%1 files deleted</source>
        <translation>%1 arquivos excluídos</translation>
    </message>
    <message>
        <source>%1 files added</source>
        <translation>%1 arquivos adicionados</translation>
    </message>
    <message>
        <source> etc.</source>
        <translation> etc.</translation>
    </message>
    <message>
        <source>The disk contents do not match the index</source>
        <translation>O conteúdo do disco não corresponde ao índice</translation>
    </message>
    <message>
        <source>The index is out of sync with the disk (%1).
Update the index?</source>
        <translation>O índice está dessincronizado com o disco (%1).
Atualizar o índice?</translation>
    </message>
    <message>
        <source>Loaded index: %1 files / %2 keywords</source>
        <translation>Índice carregado: %1 arquivos / %2 palavras-chave</translation>
    </message>
    <message>
        <source>No directory is currently open</source>
        <translation>Nenhum diretório está aberto no momento</translation>
    </message>
    <message>
        <source>Directory closed</source>
        <translation>Diretório fechado</translation>
    </message>
    <message>
        <source>Index complete: %1 files / %2 keywords in %3 s → %4</source>
        <translation>Indexação concluída: %1 arquivos / %2 palavras-chave em %3 s → %4</translation>
    </message>
    <message>
        <source>Scanning directories...</source>
        <translation>Verificando diretórios...</translation>
    </message>
    <message>
        <source>Scanning files %1 / %2</source>
        <translation>Verificando arquivos %1 / %2</translation>
    </message>
    <message>
        <source>Updating the index automatically…</source>
        <translation>Atualizando o índice automaticamente…</translation>
    </message>
    <message>
        <source>%1 files are out of sync with the index; re-parsing them in the background.</source>
        <translation>%1 arquivos estão dessincronizados com o índice; reanalisando-os em segundo plano.</translation>
    </message>
    <message>
        <source>Index updated automatically: %1 added, %2 modified, %3 deleted</source>
        <translation>Índice atualizado automaticamente: %1 adicionados, %2 modificados, %3 excluídos</translation>
    </message>
    <message>
        <source>No previous location to go back to</source>
        <translation>Não há localização anterior para voltar</translation>
    </message>
    <message>
        <source>Back: %1 : %2</source>
        <translation>Voltar: %1 : %2</translation>
    </message>
    <message>
        <source>Forward: %1 : %2</source>
        <translation>Avançar: %1 : %2</translation>
    </message>
    <message>
        <source>%1 : %2 — %3</source>
        <translation>%1 : %2 — %3</translation>
    </message>
    <message>
        <source>Opened: %1</source>
        <translation>Aberto: %1</translation>
    </message>
    <message>
        <source>&quot;%1&quot; not found in the index</source>
        <translation>&quot;%1&quot; não encontrado no índice</translation>
    </message>
    <message>
        <source>Prototype</source>
        <translation>Protótipo</translation>
    </message>
    <message>
        <source>Definition</source>
        <translation>Definição</translation>
    </message>
    <message>
        <source>Go to %1: %2 — %3 : %4</source>
        <translation>Ir para %1: %2 — %3 : %4</translation>
    </message>
    <message>
        <source>%2 for &quot;%1&quot; (%3 matches)</source>
        <translation>%2 de &quot;%1&quot; (%3 correspondências)</translation>
    </message>
    <message>
        <source>Found %2 %3 for &quot;%1&quot;. Choose one from the list above.</source>
        <translation>Encontrados %2 %3 para &quot;%1&quot;. Escolha um na lista acima.</translation>
    </message>
    <message>
        <source>Go to member definition: %1.%2 — %3 : %4</source>
        <translation>Ir para a definição do membro: %1.%2 — %3 : %4</translation>
    </message>
    <message>
        <source>The index is not ready yet. Please try again later.</source>
        <translation>O índice ainda não está pronto. Tente novamente mais tarde.</translation>
    </message>
    <message>
        <source>Searching for callers of &quot;%1&quot;...</source>
        <translation>Procurando chamadores de &quot;%1&quot;...</translation>
    </message>
    <message>
        <source>Callers of &quot;%1&quot; (%2)</source>
        <translation>Chamadores de &quot;%1&quot; (%2)</translation>
    </message>
    <message>
        <source>&quot;%1&quot; has %2 caller(s)</source>
        <translation>&quot;%1&quot; tem %2 chamador(es)</translation>
    </message>
    <message>
        <source>The project index is not ready yet. Please try again later.</source>
        <translation>O índice do projeto ainda não está pronto. Tente novamente mais tarde.</translation>
    </message>
    <message>
        <source>Please open a file first</source>
        <translation>Abra um arquivo primeiro</translation>
    </message>
    <message>
        <source>No match for &quot;%1&quot; in the current file</source>
        <translation>Nenhuma correspondência para &quot;%1&quot; no arquivo atual</translation>
    </message>
    <message>
        <source>Please enter search text</source>
        <translation>Digite o texto de pesquisa</translation>
    </message>
    <message>
        <source>Search is not supported in hex mode</source>
        <translation>A pesquisa não é suportada no modo hexadecimal</translation>
    </message>
    <message>
        <source>No files to search</source>
        <translation>Não há arquivos para pesquisar</translation>
    </message>
    <message>
        <source>Searching for &quot;%2&quot; in [%1]...</source>
        <translation>Pesquisando &quot;%2&quot; em [%1]...</translation>
    </message>
    <message>
        <source>Search &quot;%1&quot; (%2, %3 matches)</source>
        <translation>Pesquisar &quot;%1&quot; (%2, %3 correspondências)</translation>
    </message>
    <message>
        <source>&quot;%1&quot; matched %2 time(s)</source>
        <translation>&quot;%1&quot; correspondeu %2 vez(es)</translation>
    </message>
    <message>
        <source>Find</source>
        <translation>Localizar</translation>
    </message>
    <message>
        <source>Replace with</source>
        <translation>Substituir por</translation>
    </message>
    <message>
        <source>Scope</source>
        <translation>Escopo</translation>
    </message>
    <message>
        <source>Replace Next</source>
        <translation>Substituir próximo</translation>
    </message>
    <message>
        <source>Replace All</source>
        <translation>Substituir tudo</translation>
    </message>
    <message>
        <source>Close</source>
        <translation>Fechar</translation>
    </message>
    <message>
        <source>Open a file in the text editor first</source>
        <translation>Abra um arquivo no editor de texto primeiro</translation>
    </message>
    <message>
        <source>Please enter text to find</source>
        <translation>Digite o texto a localizar</translation>
    </message>
    <message>
        <source>&quot;%1&quot; not found</source>
        <translation>&quot;%1&quot; não encontrado</translation>
    </message>
    <message>
        <source>Replaced 1 occurrence</source>
        <translation>1 ocorrência substituída</translation>
    </message>
    <message>
        <source>No files to replace in</source>
        <translation>Não há arquivos para substituir</translation>
    </message>
    <message>
        <source>Failed to write file: %1</source>
        <translation>Falha ao gravar o arquivo: %1</translation>
    </message>
    <message>
        <source>No replaceable content found</source>
        <translation>Nenhum conteúdo substituível encontrado</translation>
    </message>
    <message>
        <source>Replace all complete: %1 occurrence(s) in %2 file(s)</source>
        <translation>Substituição completa: %1 ocorrência(s) em %2 arquivo(s)</translation>
    </message>
    <message>
        <source> (%1 open file(s) can be undone with Ctrl+Z)</source>
        <translation> (%1 arquivo(s) aberto(s) podem ser desfeitos com Ctrl+Z)</translation>
    </message>
    <message>
        <source>Go to Line</source>
        <translation>Ir para a linha</translation>
    </message>
    <message>
        <source>Line number: </source>
        <translation>Número da linha: </translation>
    </message>
    <message>
        <source>Jumped to line %1</source>
        <translation>Saltou para a linha %1</translation>
    </message>
    <message>
        <source>Switch Editor</source>
        <translation>Alternar editor</translation>
    </message>
    <message>
        <source>“%1” has unsaved changes that will be lost. Save first?</source>
        <translation>“%1” tem alterações não salvas que serão perdidas. Salvar primeiro?</translation>
    </message>
    <message>
        <source>Image Preview</source>
        <translation>Pré-visualização de imagem</translation>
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
        <translation>Alternado para %1: %2</translation>
    </message>
    <message>
        <source>The current file is not an HTML page</source>
        <translation>O arquivo atual não é uma página HTML</translation>
    </message>
    <message>
        <source>Open in Browser</source>
        <translation>Abrir no navegador</translation>
    </message>
    <message>
        <source>“%1” has unsaved changes; the browser will load the version on disk. Save first?</source>
        <translation>“%1” tem alterações não salvas; o navegador carregará a versão no disco. Salvar primeiro?</translation>
    </message>
    <message>
        <source>No usable browser found; cannot open: %1</source>
        <translation>Nenhum navegador utilizável encontrado; não é possível abrir: %1</translation>
    </message>
    <message>
        <source>the system default browser</source>
        <translation>o navegador padrão do sistema</translation>
    </message>
    <message>
        <source>Opened %2 with %1</source>
        <translation>Aberto %2 com %1</translation>
    </message>
    <message>
        <source>Fit to Window(F9)</source>
        <translation>Ajustar à janela(F9)</translation>
    </message>
    <message>
        <source>Image(F10)</source>
        <translation>Imagem(F10)</translation>
    </message>
    <message>
        <source>TXT(F10)</source>
        <translation>TXT(F10)</translation>
    </message>
    <message>
        <source>Format Code</source>
        <translation>Formatar código</translation>
    </message>
    <message>
        <source>astyle (Artistic Style) was not found.

Please install it and try again, for example:
    sudo apt install astyle

Or download it from https://astyle.sourceforge.net.</source>
        <translation>astyle (Artistic Style) não foi encontrado.

Instale-o e tente novamente, por exemplo:
    sudo apt install astyle

Ou baixe-o em https://astyle.sourceforge.net.</translation>
    </message>
    <message>
        <source>The current file type is not supported by astyle: %1</source>
        <translation>O tipo de arquivo atual não é suportado pelo astyle: %1</translation>
    </message>
    <message>
        <source>“%1” has unsaved changes and must be saved before formatting. Save now?</source>
        <translation>“%1” tem alterações não salvas e deve ser salvo antes da formatação. Salvar agora?</translation>
    </message>
    <message>
        <source>Cannot detect the current code style automatically. Enter astyle options manually:</source>
        <translation>Não é possível detectar o estilo de código atual automaticamente. Digite as opções do astyle manualmente:</translation>
    </message>
    <message>
        <source>Cannot start astyle: %1</source>
        <translation>Não é possível iniciar o astyle: %1</translation>
    </message>
    <message>
        <source>astyle timed out</source>
        <translation>astyle esgotou o tempo</translation>
    </message>
    <message>
        <source>astyle failed (exit code %1).

%2</source>
        <translation>astyle falhou (código de saída %1).

%2</translation>
    </message>
    <message>
        <source>astyle rejected the auto-detected options:
%1

Edit them and retry:</source>
        <translation>astyle rejeitou as opções detectadas automaticamente:
%1

Edite-as e tente novamente:</translation>
    </message>
    <message>
        <source>Code formatting cancelled</source>
        <translation>Formatação de código cancelada</translation>
    </message>
    <message>
        <source>Cannot read the formatting result: %1</source>
        <translation>Não é possível ler o resultado da formatação: %1</translation>
    </message>
    <message>
        <source>Formatted: %1 (%2)</source>
        <translation>Formatado: %1 (%2)</translation>
    </message>
    <message>
        <source>(No records)</source>
        <translation>(Sem registros)</translation>
    </message>
    <message>
        <source>More...</source>
        <translation>Mais...</translation>
    </message>
    <message>
        <source>Directory does not exist: </source>
        <translation>O diretório não existe: </translation>
    </message>
    <message>
        <source>No recent directories</source>
        <translation>Nenhum diretório recente</translation>
    </message>
    <message>
        <source>First Opened</source>
        <translation>Primeira abertura</translation>
    </message>
    <message>
        <source>Last Opened</source>
        <translation>Última abertura</translation>
    </message>
    <message>
        <source>Save</source>
        <translation>Salvar</translation>
    </message>
    <message>
        <source>Don&apos;t Save</source>
        <translation>Não salvar</translation>
    </message>
    <message>
        <source>File not found: %1</source>
        <translation>Arquivo não encontrado: %1</translation>
    </message>
    <message>
        <source>Opened with the system default application: %1</source>
        <translation>Aberto com o aplicativo padrão do sistema: %1</translation>
    </message>
    <message>
        <source>No application is associated with this file type: %1</source>
        <translation>Nenhum aplicativo está associado a este tipo de arquivo: %1</translation>
    </message>
    <message>
        <source>Open File</source>
        <translation>Abrir arquivo</translation>
    </message>
    <message>
        <source>Cannot Preview Image</source>
        <translation>Não foi possível pré-visualizar a imagem</translation>
    </message>
    <message>
        <source>Cannot preview image &quot;%1&quot;.</source>
        <translation>Não foi possível pré-visualizar a imagem &quot;%1&quot;.</translation>
    </message>
    <message>
        <source>The file may be corrupted, or this format is not supported in this version.</source>
        <translation>O arquivo pode estar corrompido, ou este formato não é suportado nesta versão.</translation>
    </message>
    <message>
        <source>Reason: %1</source>
        <translation>Motivo: %1</translation>
    </message>
    <message>
        <source>View as Hex</source>
        <translation>Visualizar como hexadecimal</translation>
    </message>
    <message>
        <source> ●</source>
        <translation> ●</translation>
    </message>
    <message>
        <source>Unsaved Changes</source>
        <translation>Alterações não salvas</translation>
    </message>
    <message>
        <source>“%1” has unsaved changes. Save now?</source>
        <translation>“%1” tem alterações não salvas. Salvar agora?</translation>
    </message>
    <message>
        <source>Close Others</source>
        <translation>Fechar os outros</translation>
    </message>
    <message>
        <source>Close All to the Right</source>
        <translation>Fechar todos à direita</translation>
    </message>
    <message>
        <source>Close All</source>
        <translation>Fechar todos</translation>
    </message>
    <message>
        <source>Stopping indexing...</source>
        <translation>Parando a indexação...</translation>
    </message>
    <message>
        <source>An AI session is running</source>
        <translation>Uma sessão de IA está em andamento</translation>
    </message>
    <message>
        <source>The AI is still handling the current request; quitting now interrupts this session.

Quit anyway?</source>
        <translation>A IA ainda está processando a solicitação atual; sair agora interrompe esta sessão.

Sair mesmo assim?</translation>
    </message>
    <message>
        <source>Keep waiting</source>
        <translation>Continuar aguardando</translation>
    </message>
    <message>
        <source>Repeated targets %1 times (%2 KB)</source>
        <translation>Alvos repetidos %1 vezes (%2 KB)</translation>
    </message>
    <message>
        <source> (round %1 dropped %2 percentage points)</source>
        <translation>(a rodada %1 caiu %2 pontos percentuais)</translation>
    </message>
    <message>
        <source> (round %1 dropped %2 percentage points, matching the history compaction recorded for that round)</source>
        <translation>(a rodada %1 caiu %2 pontos percentuais, em linha com a compactação do histórico registrada nessa rodada)</translation>
    </message>
    <message>
        <source> (round %1 dropped %2 percentage points: that round has a history compaction record, but the prefix cache was mostly preserved, so the drop comes mainly from new content)</source>
        <translation>(a rodada %1 caiu %2 pontos percentuais: essa rodada tem registro de compactação do histórico, mas o cache de prefixo foi preservado em grande parte, então a queda vem principalmente do conteúdo novo)</translation>
    </message>
    <message>
        <source> (round %1 dropped %2 percentage points: input grew from %3 to %4 tokens; new content diluted the hit rate, with no history compaction)</source>
        <translation>(a rodada %1 caiu %2 pontos percentuais: a entrada cresceu de %3 para %4 tokens; o conteúdo novo diluiu a taxa de acerto e não houve compactação do histórico)</translation>
    </message>
    <message>
        <source> (round %1 dropped %2 percentage points: the cached prefix shrank without a history compaction record for that round; aged tool results or other prefix rewrites may be responsible)</source>
        <translation>(a rodada %1 caiu %2 pontos percentuais: o prefixo em cache encurtou sem um registro de compactação do histórico nessa rodada; pode ser resultado do envelhecimento de resultados de ferramentas ou de outras reescritas de prefixo)</translation>
    </message>
</context>
<context>
    <name>OpenAiCompatProvider</name>
    <message>
        <source>The reply was truncated at the length limit and may be incomplete</source>
        <translation>A resposta foi truncada no limite de comprimento e pode estar incompleta</translation>
    </message>
    <message>
        <source>Response too large (over %1 MB), aborted</source>
        <translation>Resposta muito grande (mais de %1 MB), abortada</translation>
    </message>
    <message>
        <source>The cumulative active-time limit was reached; this answer was wrapped up and staged edits were not committed.</source>
        <translation>O limite acumulado de tempo ativo foi atingido; esta resposta foi encerrada e as alterações preparadas não foram confirmadas.</translation>
    </message>
    <message>
        <source>The previous request is still running</source>
        <translation>A solicitação anterior ainda está em andamento</translation>
    </message>
    <message>
        <source>No endpoint URL configured; set one in AI Settings</source>
        <translation>Nenhuma URL de endpoint configurada; defina uma em Configurações de IA</translation>
    </message>
    <message>
        <source>No project to resume</source>
        <translation>Nenhum projeto para retomar</translation>
    </message>
    <message>
        <source>This run already finished normally; no resume is needed</source>
        <translation>Esta execução já terminou normalmente; não precisa ser retomada</translation>
    </message>
    <message>
        <source>This run has no resumable history</source>
        <translation>Esta execução não tem histórico retomável</translation>
    </message>
    <message>
        <source>The staging base changed while suspended for these files, so their staged edits were discarded: %1</source>
        <translation>A base de preparação destes arquivos mudou enquanto estava suspensa, então as alterações preparadas foram descartadas: %1</translation>
    </message>
    <message>
        <source>Failed to resume the run</source>
        <translation>Falha ao retomar a execução</translation>
    </message>
    <message>
        <source>Preparing the workspace checkpoint…</source>
        <translation>Preparando o ponto de verificação do espaço de trabalho…</translation>
    </message>
    <message>
        <source>Resume run</source>
        <translation>Retomar execução</translation>
    </message>
    <message>
        <source>AI request</source>
        <translation>Solicitação da IA</translation>
    </message>
    <message>
        <source>Before AI request: %1</source>
        <translation>Antes da solicitação da IA: %1</translation>
    </message>
    <message>
        <source>Failed to create the workspace checkpoint: %1</source>
        <translation>Falha ao criar o ponto de verificação do espaço de trabalho: %1</translation>
    </message>
    <message>
        <source>Request too large (%1 MB, limit %2 MB); please attach fewer files or less selected text</source>
        <translation>Solicitação muito grande (%1 MB, limite %2 MB); anexe menos arquivos ou menos texto selecionado</translation>
    </message>
    <message>
        <source>Request content is too large (limit %1 MB); reduce attached files or the selection</source>
        <translation>O conteúdo da solicitação é muito grande (limite %1 MB); reduza os arquivos anexados ou a seleção</translation>
    </message>
    <message>
        <source>The model wrote a tool call as plain text, so no tools were run this turn. To let the AI read files or query the index, enable &quot;Allow AI to use project tools&quot; in AI settings and retry; if this keeps happening, switch to another model.</source>
        <translation>O modelo escreveu a chamada de ferramenta como texto simples, portanto nenhuma ferramenta foi executada nesta rodada. Para permitir que a IA leia arquivos ou consulte o índice, ative &quot;Permitir que a IA use ferramentas do projeto&quot; nas configurações de IA e tente novamente; se isso continuar acontecendo, mude de modelo.</translation>
    </message>
    <message>
        <source>The answer was truncated at the length limit and its whole-file rewrite suggestions were discarded; retry, or ask the model to edit in chunks with apply_patch</source>
        <translation>A resposta foi truncada no limite de comprimento e suas sugestões de reescrita completa foram descartadas; tente novamente ou peça ao modelo que edite em partes com apply_patch</translation>
    </message>
</context>
<context>
    <name>PatchApplier</name>
    <message>
        <source>Restore staged patch: the entry is not an object</source>
        <translation>Restaurar patch preparado: a entrada não é um objeto</translation>
    </message>
    <message>
        <source>Restore staged patch: invalid path %1</source>
        <translation>Restaurar patch preparado: caminho inválido %1</translation>
    </message>
    <message>
        <source>The model output was truncated at the length limit; the unconfirmed changes staged in this turn were discarded</source>
        <translation>A saída do modelo foi truncada no limite de comprimento; as alterações preparadas e não confirmadas desta rodada foram descartadas</translation>
    </message>
    <message>
        <source>The following files have unsaved changes in the editor and were not committed: %1. Save or discard the changes and retry.</source>
        <translation>Os seguintes arquivos têm alterações não salvas no editor e não foram confirmados: %1. Salve ou descarte as alterações e tente novamente.</translation>
    </message>
    <message>
        <source>%1 (%2 → %3 lines)</source>
        <translation>%1 (%2 → %3 linhas)</translation>
    </message>
    <message>
        <source>%1 (new, %2 lines)</source>
        <translation>%1 (novo, %2 linhas)</translation>
    </message>
    <message>
        <source>%1 (deleted, %2 lines)</source>
        <translation>%1 (excluído, %2 linhas)</translation>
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
        <translation>Esta execução</translation>
    </message>
    <message>
        <source>Allowed per subcommand</source>
        <translation>Permitido por subcomando</translation>
    </message>
    <message>
        <source>Exact command</source>
        <translation>Comando exato</translation>
    </message>
    <message>
        <source>Cannot write file: %1 (%2)</source>
        <translation>Não é possível gravar o arquivo: %1 (%2)</translation>
    </message>
    <message>
        <source>Failed to write file: %1</source>
        <translation>Falha ao gravar o arquivo: %1</translation>
    </message>
    <message>
        <source>Cannot set the permissions of the configuration file: %1</source>
        <translation>Não é possível definir as permissões do arquivo de configuração: %1</translation>
    </message>
    <message>
        <source>Unknown</source>
        <translation>Desconhecido</translation>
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
        <translation>run store: outro processo está gravando o registro de execução</translation>
    </message>
    <message>
        <source>run store: cannot create %1</source>
        <translation>run store: não é possível criar %1</translation>
    </message>
    <message>
        <source>run store: missing project root or invalid run_id</source>
        <translation>run store: raiz do projeto ausente ou run_id inválido</translation>
    </message>
    <message>
        <source>run store: cannot write %1</source>
        <translation>run store: não é possível gravar %1</translation>
    </message>
    <message>
        <source>run store: commit failed %1</source>
        <translation>run store: falha ao confirmar %1</translation>
    </message>
    <message>
        <source>run store: the record is empty</source>
        <translation>run store: o registro está vazio</translation>
    </message>
    <message>
        <source>run store: cannot read %1</source>
        <translation>run store: não é possível ler %1</translation>
    </message>
    <message>
        <source>run store: JSON parse failed %1</source>
        <translation>run store: falha ao analisar o JSON %1</translation>
    </message>
    <message>
        <source>run store: snapshot schema %1 is newer than the supported %2</source>
        <translation>run store: o esquema do snapshot %1 é mais recente que o suportado %2</translation>
    </message>
    <message>
        <source>run store: the records list is empty</source>
        <translation>run store: a lista de registros está vazia</translation>
    </message>
    <message>
        <source>run store: invalid run_id</source>
        <translation>run store: run_id inválido</translation>
    </message>
    <message>
        <source>run store: cannot remove %1</source>
        <translation>run store: não é possível remover %1</translation>
    </message>
</context>
<context>
    <name>TaskStore</name>
    <message>
        <source>task store: missing project root or invalid task_id</source>
        <translation>task store: raiz do projeto ausente ou task_id inválido</translation>
    </message>
    <message>
        <source>task store: cannot create %1</source>
        <translation>task store: não é possível criar %1</translation>
    </message>
    <message>
        <source>task store: cannot write %1</source>
        <translation>task store: não é possível gravar %1</translation>
    </message>
    <message>
        <source>task store: commit failed %1</source>
        <translation>task store: falha ao confirmar %1</translation>
    </message>
    <message>
        <source>task store: the record is empty</source>
        <translation>task store: o registro está vazio</translation>
    </message>
    <message>
        <source>task store: cannot read %1</source>
        <translation>task store: não é possível ler %1</translation>
    </message>
    <message>
        <source>task store: JSON parse failed %1</source>
        <translation>task store: falha ao analisar o JSON %1</translation>
    </message>
    <message>
        <source>task store: record schema %1 is newer than the supported %2</source>
        <translation>task store: o esquema do registro %1 é mais recente que o suportado %2</translation>
    </message>
</context>
<context>
    <name>TlsPinChangeDialog</name>
    <message>
        <source>TLS certificate fingerprint changed</source>
        <translation>A impressão digital do certificado TLS mudou</translation>
    </message>
    <message>
        <source>The certificate presented in the TLS handshake with %1 does not match the saved pin.
The request was aborted before the API key and source code were sent, so the server never received this request body.</source>
        <translation>O certificado apresentado no handshake TLS com %1 não corresponde ao valor fixado salvo.
A solicitação foi abortada antes de a chave de API e o código-fonte serem enviados, portanto o servidor nunca recebeu o corpo desta solicitação.</translation>
    </message>
    <message>
        <source>Assessment: issuer and subject are unchanged, so this may be a normal server renewal.
A fingerprint change alone does not prove safety, though; update only if you trust the current network.</source>
        <translation>Avaliação: o emissor e o assunto não mudaram, portanto isso pode ser uma renovação normal do servidor.
No entanto, uma alteração de impressão digital por si só não prova segurança; atualize somente se confiar na rede atual.</translation>
    </message>
    <message>
        <source>Assessment: issuer or subject changed, which is a higher risk.
A server certificate change or a CDN node switch can cause this, but it may also mean the certificate is being replaced by an intermediate gateway. Confirm that the current network is trustworthy, and verify it through an out-of-band channel if necessary.</source>
        <translation>Avaliação: o emissor ou o assunto mudou, o que representa um risco maior.
Uma alteração de certificado do servidor ou uma mudança de nó CDN pode causar isso, mas também pode significar que o certificado está sendo substituído por um gateway intermediário. Confirme que a rede atual é confiável e, se necessário, verifique por um canal externo.</translation>
    </message>
    <message>
        <source>Assessment: the old record has no certificate details (the fingerprint was saved before the upgrade), so a normal renewal cannot be ruled in or out.
Treat it as high risk: verify it through an out-of-band channel before deciding whether to update.</source>
        <translation>Avaliação: o registro antigo não tem detalhes do certificado (a impressão digital foi salva antes da atualização), portanto não é possível determinar se é uma renovação normal.
Trate como risco alto: verifique por um canal externo antes de decidir se atualiza.</translation>
    </message>
    <message>
        <source>Full SHA-256 fingerprint; select it to copy</source>
        <translation>Impressão digital SHA-256 completa; selecione para copiar</translation>
    </message>
    <message>
        <source>(not recorded)</source>
        <translation>(não registrado)</translation>
    </message>
    <message>
        <source>Host</source>
        <translation>Host</translation>
    </message>
    <message>
        <source>Saved fingerprint</source>
        <translation>Impressão digital salva</translation>
    </message>
    <message>
        <source>Backup fingerprints</source>
        <translation>Impressões digitais de backup</translation>
    </message>
    <message>
        <source>%1 entries:
%2</source>
        <translation>%1 entradas:
%2</translation>
    </message>
    <message>
        <source>Current fingerprint</source>
        <translation>Impressão digital atual</translation>
    </message>
    <message>
        <source>(could not read the certificate)</source>
        <translation>(não foi possível ler o certificado)</translation>
    </message>
    <message>
        <source>Saved issuer</source>
        <translation>Emissor salvo</translation>
    </message>
    <message>
        <source>Current issuer</source>
        <translation>Emissor atual</translation>
    </message>
    <message>
        <source>Saved subject</source>
        <translation>Assunto salvo</translation>
    </message>
    <message>
        <source>Current subject</source>
        <translation>Assunto atual</translation>
    </message>
    <message>
        <source>Saved validity</source>
        <translation>Validade salva</translation>
    </message>
    <message>
        <source>Current validity</source>
        <translation>Validade atual</translation>
    </message>
    <message>
        <source>Updating only changes the fingerprint saved on this machine (the old one is kept as a backup); the aborted request is retried automatically.</source>
        <translation>A atualização altera apenas a impressão digital salva nesta máquina (a antiga é mantida como backup); a solicitação abortada é tentada novamente automaticamente.</translation>
    </message>
    <message>
        <source>I confirm this is a normal server renewal and I trust the current network</source>
        <translation>Confirmo que esta é uma renovação normal do servidor e confio na rede atual</translation>
    </message>
    <message>
        <source>I have verified this certificate change (for example a server certificate change or a CDN switch) and want to update the pin</source>
        <translation>Verifiquei esta alteração de certificado (por exemplo, uma alteração de certificado do servidor ou de CDN) e desejo atualizar o valor fixado</translation>
    </message>
    <message>
        <source>Abort only, do not update</source>
        <translation>Apenas abortar, sem atualizar</translation>
    </message>
    <message>
        <source>Update fingerprint</source>
        <translation>Atualizar impressão digital</translation>
    </message>
</context>
<context>
    <name>TlsPolicy</name>
    <message>
        <source>Invalid endpoint URL: it must include a host name, for example https://api.example.com/v1</source>
        <translation>Endereço da API inválido: é preciso incluir um nome de host, por exemplo https://api.example.com/v1</translation>
    </message>
    <message>
        <source>The endpoint URL must not contain a user name or password; put the credentials in the API key field.</source>
        <translation>O endereço da API não pode conter nome de usuário nem senha; coloque as credenciais no campo de chave de API.</translation>
    </message>
    <message>
        <source>Only https is allowed: this address uses plain http, so the API key, your prompts and source code can be read directly by a gateway or onlooker on the same network. Loopback addresses (127.0.0.1/::1/localhost) may still use http.</source>
        <translation>Somente https é permitido: este endereço usa http sem criptografia, então a chave de API, suas perguntas e o código-fonte podem ser lidos diretamente por um gateway ou por qualquer um na mesma rede. Endereços de loopback (127.0.0.1/::1/localhost) ainda podem usar http.</translation>
    </message>
    <message>
        <source>The endpoint URL is missing the https:// prefix.</source>
        <translation>O endereço da API não tem o prefixo https://.</translation>
    </message>
    <message>
        <source>Only https is supported; loopback addresses may also use http.</source>
        <translation>Somente https é suportado; endereços de loopback também podem usar http.</translation>
    </message>
    <message>
        <source>Unknown</source>
        <translation>Desconhecido</translation>
    </message>
    <message>
        <source>%1 to %2</source>
        <translation>%1 a %2</translation>
    </message>
    <message>
        <source>The server certificate public key could not be read, so this request was rejected.</source>
        <translation>Não foi possível ler a chave pública do certificado do servidor, então esta solicitação foi recusada.</translation>
    </message>
    <message>
        <source>The server certificate public-key fingerprint does not match the stored one (host %1). The server may have changed its certificate or switched CDN nodes, or an intermediary gateway may have replaced the certificate. The request was not sent; if you confirm that the server really changed its certificate, you can update the fingerprint in the AI model settings.</source>
        <translation>A impressão digital da chave pública do certificado do servidor não corresponde à armazenada (host %1). O servidor pode ter trocado o certificado ou de nó de CDN, ou um gateway intermediário pode ter substituído o certificado. A solicitação não foi enviada; se confirmar que o servidor realmente trocou o certificado, você pode atualizar a impressão digital nas configurações do modelo de IA.</translation>
    </message>
</context>
<context>
    <name>TlsTrustDialog</name>
    <message>
        <source>First connection: confirm and record the certificate</source>
        <translation>Primeira conexão: confirmar e registrar o certificado</translation>
    </message>
    <message>
        <source>Connecting to %1.

The host name matches and system CA validation passed. This time the public key fingerprint of the server certificate will be recorded, so later connections can be checked for replacement.</source>
        <translation>Conectando a %1.

O nome do host corresponde e a validação com as CAs do sistema passou. Desta vez, a impressão digital da chave pública do certificado do servidor será registrada, para que conexões posteriores possam ser verificadas quanto a substituições.</translation>
    </message>
    <message>
        <source>Host</source>
        <translation>Host</translation>
    </message>
    <message>
        <source>Issuer</source>
        <translation>Emissor</translation>
    </message>
    <message>
        <source>Valid</source>
        <translation>Validade</translation>
    </message>
    <message>
        <source>(no certificate obtained)</source>
        <translation>(nenhum certificado obtido)</translation>
    </message>
    <message>
        <source>Copy fingerprint</source>
        <translation>Copiar impressão digital</translation>
    </message>
    <message>
        <source>Public key fingerprint (SHA-256)</source>
        <translation>Impressão digital da chave pública (SHA-256)</translation>
    </message>
    <message>
        <source>On the first connection a fingerprint cannot reveal a man-in-the-middle: it only proves identity when compared with a value obtained through an out-of-band channel.

If you are on a public network, check whether the &quot;Issuer&quot; above is the gateway&apos;s TLS inspection proxy; if you cannot tell, cancel and connect from a trusted network instead. You do not need to judge whether the fingerprint itself is &quot;safe&quot;; it is recorded so that later connections can be checked for changes.</source>
        <translation>Na primeira conexão, uma impressão digital não pode revelar um intermediário: ela só prova identidade quando comparada com um valor obtido por um canal externo.

Se estiver em uma rede pública, verifique se o &quot;Emissor&quot; acima é o proxy de inspeção TLS do gateway; se não puder determinar, cancele e conecte-se a partir de uma rede confiável. Você não precisa julgar se a impressão digital em si é &quot;segura&quot;; ela é registrada para que conexões posteriores possam ser verificadas quanto a alterações.</translation>
    </message>
    <message>
        <source>Continue and record</source>
        <translation>Continuar e registrar</translation>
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
        <translation>(desconhecido)</translation>
    </message>
    <message>
        <source># Session trace

(no messages)
</source>
        <translation># Rastro da sessão

(sem mensagens)
</translation>
    </message>
    <message>
        <source>(untitled)</source>
        <translation>(sem título)</translation>
    </message>
    <message>
        <source># Session trace: %1</source>
        <translation># Rastro da sessão: %1</translation>
    </message>
    <message>
        <source>- Session ID: %1</source>
        <translation>- ID da sessão: %1</translation>
    </message>
    <message>
        <source>- Created: %1</source>
        <translation>- Criada: %1</translation>
    </message>
    <message>
        <source>- Updated: %1</source>
        <translation>- Atualizada: %1</translation>
    </message>
    <message>
        <source>- Messages: %1</source>
        <translation>- Mensagens: %1</translation>
    </message>
    <message>
        <source>- Tool calls: %1</source>
        <translation>- Chamadas de ferramenta: %1</translation>
    </message>
    <message>
        <source>- Failed: %1</source>
        <translation>- Falhas: %1</translation>
    </message>
    <message>
        <source>- Cache hits: %1</source>
        <translation>- Acertos de cache: %1</translation>
    </message>
    <message>
        <source>## Usage</source>
        <translation>## Uso</translation>
    </message>
    <message>
        <source>Unknown</source>
        <translation>Desconhecido</translation>
    </message>
    <message>
        <source>- Cost: %1</source>
        <translation>- Custo: %1</translation>
    </message>
    <message>
        <source>## Tool statistics (top 10 by total time)</source>
        <translation>## Estatísticas de ferramentas (top 10 por tempo total)</translation>
    </message>
    <message>
        <source>(no tool calls)</source>
        <translation>(sem chamadas de ferramenta)</translation>
    </message>
    <message>
        <source>| Name | Count | Failed | Cache | Total | Max | Median |</source>
        <translation>| Nome | Vezes | Falhas | Cache | Total | Máx. | Mediana |</translation>
    </message>
    <message>
        <source>## Per round</source>
        <translation>## Por rodada</translation>
    </message>
    <message>
        <source>| Round | Tools | Failed | Elapsed |</source>
        <translation>| Rodada | Ferramentas | Falhas | Duração |</translation>
    </message>
    <message>
        <source>| Round %1 | %2 | %3 | %4 ms |</source>
        <translation>| Rodada %1 | %2 | %3 | %4 ms |</translation>
    </message>
    <message>
        <source>## Trace details</source>
        <translation>## Detalhes do rastro</translation>
    </message>
    <message>
        <source>Failed</source>
        <translation>Falha</translation>
    </message>
    <message>
        <source>Cache</source>
        <translation>Cache</translation>
    </message>
    <message>
        <source>OK</source>
        <translation>Sucesso</translation>
    </message>
    <message>
        <source>- [%1] round %2 %3 (%4, %5ms) args: %6 result: %7</source>
        <translation>- [%1] rodada %2 %3 (%4, %5ms) args: %6 resultado: %7</translation>
    </message>
</context>
<context>
    <name>WorkspaceCheckpoint</name>
    <message>
        <source>%1: cannot start git</source>
        <translation>%1: não é possível iniciar o git</translation>
    </message>
    <message>
        <source>%1: git timed out and was terminated</source>
        <translation>%1: o git excedeu o tempo e foi encerrado</translation>
    </message>
    <message>
        <source>%1: git exited with code %2</source>
        <translation>%1: o git terminou com o código %2</translation>
    </message>
    <message>
        <source>git rev-parse --git-dir failed</source>
        <translation>git rev-parse --git-dir falhou</translation>
    </message>
    <message>
        <source>git rev-parse --git-dir returned no output</source>
        <translation>git rev-parse --git-dir não retornou saída</translation>
    </message>
    <message>
        <source>git add failed</source>
        <translation>git add falhou</translation>
    </message>
    <message>
        <source>git write-tree failed</source>
        <translation>git write-tree falhou</translation>
    </message>
    <message>
        <source>Cannot generate a unique checkpoint id</source>
        <translation>Não é possível gerar um id de ponto de verificação único</translation>
    </message>
    <message>
        <source>git commit-tree failed</source>
        <translation>git commit-tree falhou</translation>
    </message>
    <message>
        <source>git update-ref failed</source>
        <translation>git update-ref falhou</translation>
    </message>
    <message>
        <source>Checkpoint not found: %1</source>
        <translation>Ponto de verificação não encontrado: %1</translation>
    </message>
    <message>
        <source>git ls-tree failed</source>
        <translation>git ls-tree falhou</translation>
    </message>
    <message>
        <source>git ls-files failed</source>
        <translation>git ls-files falhou</translation>
    </message>
    <message>
        <source>git checkout failed</source>
        <translation>git checkout falhou</translation>
    </message>
    <message>
        <source>git clean failed</source>
        <translation>git clean falhou</translation>
    </message>
    <message>
        <source>These files could not be deleted: %1</source>
        <translation>Não foi possível excluir estes arquivos: %1</translation>
    </message>
    <message>
        <source>git for-each-ref failed</source>
        <translation>git for-each-ref falhou</translation>
    </message>
    <message>
        <source>Cannot create the object directory: %1</source>
        <translation>Não é possível criar o diretório de objetos: %1</translation>
    </message>
    <message>
        <source>Cannot write the object: %1</source>
        <translation>Não é possível gravar o objeto: %1</translation>
    </message>
    <message>
        <source>The project has more than %1 files, so no whole-round directory checkpoint was created; AI file changes can still be rolled back file by file in &quot;Edit history&quot;. Consider using a git repository for whole-round rollback</source>
        <translation>O projeto tem mais de %1 arquivos, então nenhum ponto de verificação de diretório da rodada inteira foi criado; as alterações da IA em arquivos ainda podem ser revertidas arquivo por arquivo em &quot;Histórico de edições&quot;. Considere usar um repositório git para reverter a rodada inteira</translation>
    </message>
    <message>
        <source>The workspace exceeds 2GB, so no whole-round directory checkpoint was created; AI file changes can still be rolled back file by file in &quot;Edit history&quot;. Consider shrinking the workspace or using a git repository</source>
        <translation>O espaço de trabalho excede 2GB, então nenhum ponto de verificação de diretório da rodada inteira foi criado; as alterações da IA em arquivos ainda podem ser revertidas arquivo por arquivo em &quot;Histórico de edições&quot;. Considere reduzir o espaço de trabalho ou usar um repositório git</translation>
    </message>
    <message>
        <source>Checkpoint manifest is corrupt: %1</source>
        <translation>O manifesto do ponto de verificação está corrompido: %1</translation>
    </message>
    <message>
        <source>Cannot create the checkpoint directory: %1</source>
        <translation>Não é possível criar o diretório do ponto de verificação: %1</translation>
    </message>
    <message>
        <source>Failed to write the checkpoint manifest: %1</source>
        <translation>Falha ao gravar o manifesto do ponto de verificação: %1</translation>
    </message>
    <message>
        <source>Cannot write to the checkpoint directory: %1</source>
        <translation>Não é possível gravar no diretório do ponto de verificação: %1</translation>
    </message>
    <message>
        <source>These files could not be restored: %1</source>
        <translation>Não foi possível restaurar estes arquivos: %1</translation>
    </message>
    <message>
        <source>The project directory is not available: %1</source>
        <translation>O diretório do projeto não está disponível: %1</translation>
    </message>
    <message>
        <source>Invalid checkpoint id: %1</source>
        <translation>Id de ponto de verificação inválido: %1</translation>
    </message>
</context>
</TS>
