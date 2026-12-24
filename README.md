# Interactive Tree

> Uma proposta de evolução do comando `tree` para permitir interação com a árvore de diretórios através do mouse, preservando a representação tradicional do `tree`.

## Como instalar

No Debian e derivados:

```bash
sudo apt install git build-essential
git clone https://github.com/otluiz/Interactive-tree.git
cd Interactive-tree
./install_local.sh
~/.local/bin/tree --interactive ~
```

* clique em um diretório: abre ou fecha;
* duplo clique em um arquivo de texto: abre no editor;
* botão direito: menu para abrir o arquivo ou copiar o caminho;
* tecla `q`: sai.

A instalação vale só para o seu usuário e não altera o pacote `tree` do Debian. Se `tree --interactive` não for reconhecido, abra uma nova sessão, para que `~/.local/bin` entre no `PATH`.

Para desfazer:

```bash
rm ~/.local/bin/tree ~/.local/share/man/man1/tree.1
```

Este é um protótipo não oficial: não faz parte do Debian nem do projeto original.

---

## 1. Visão geral

Este projeto investiga e prototipa uma extensão do comando [`tree`](https://oldmanprogrammer.net/source.php?dir=projects/tree) para torná-lo **interativo através do mouse**, de maneira semelhante à experiência de navegação oferecida pelo **Dired do Emacs**.

A ideia central é simples:

```text
tree
 │
 ├── mantém a árvore tradicional
 │
 └── adiciona interação
       │
       ├── mouse
       ├── seleção de nós
       └── ações sobre arquivos e diretórios
```

O objetivo **não é transformar o `tree` em um gerenciador de arquivos**, nem substituir sua representação hierárquica por HTML ou outra estrutura.

A árvore continua sendo uma árvore.

A diferença é que seus elementos passam a poder ser **identificados e acionados pelo mouse**.

---

## 2. Motivação

O comando `tree` é excelente para visualizar a estrutura hierárquica de diretórios:

```text
/home/
├── lost+found
├── otluiz
│   ├── Área de trabalho
│   ├── bash_alias.txt
│   └── Workspace
└── socorro
    ├── Área de trabalho
    ├── Documentos
    └── Vídeos

```

Entretanto, essa representação é essencialmente estática.

O usuário pode visualizar a árvore, mas não pode interagir diretamente com seus nós.

A proposta deste projeto é investigar se essa mesma representação poderia oferecer uma experiência mais próxima de uma interface navegável, mantendo a simplicidade e a semântica do `tree`.

A inspiração é o **Dired do Emacs**:

* a listagem continua sendo uma listagem;
* arquivos e diretórios continuam sendo representados textualmente;
* mas os elementos da listagem podem ser identificados e acionados;
* a interface continua centrada na estrutura do sistema de arquivos.

---

## 3. Objetivo

Investigar, implementar e avaliar uma possível opção:

```bash
tree --interactive home/
```

ou, eventualmente, uma forma curta que venha a ser definida posteriormente.

Nesse modo, a árvore tradicional do `tree` deverá continuar sendo reconhecível, mas seus nós poderão ser manipulados através do mouse.

### Exemplo conceitual

```text
/home
├── lost+found
├── otluiz
└── socorro
```

O usuário poderia, por exemplo:

* passar o mouse sobre um arquivo;
* identificar visualmente o elemento;
* clicar no arquivo;
* abrir o arquivo através da aplicação apropriada;
* clicar em um diretório;
* expandir ou recolher sua representação na árvore.

O comportamento exato ainda será definido durante a fase de prototipação.

---

## 4. Princípios do projeto

### 4.1 Preservar a ideia do `tree`

A representação fundamental permanece:

```text
diretório
├── diretório
│   ├── arquivo
│   └── arquivo
└── arquivo
```

A interação é uma extensão dessa representação, não uma substituição.

### 4.2 Não utilizar HTML como modelo da árvore

O projeto não pretende simplesmente utilizar a opção HTML do `tree` ou transformar sua saída em uma página web.

A proposta é investigar uma **árvore interativa no próprio ambiente de terminal**, preservando a experiência visual do comando.

### 4.3 Compatibilidade

O comportamento tradicional deverá permanecer inalterado quando o usuário executar:

```bash
tree exams/
```

A funcionalidade interativa deverá ser explicitamente ativada, inicialmente através de:

```bash
tree --interactive exams/
```

### 4.4 Interação centrada no mouse

O principal mecanismo de interação é o **mouse**.

A inspiração é a interação proporcionada pelo Dired do Emacs, e não a criação de uma interface tradicional baseada exclusivamente em menus, teclas ou widgets.

A possibilidade de navegação através do teclado poderá ser investigada posteriormente, mas **não é requisito inicial do projeto**.

---

## 5. O que significa "interativo"?

Neste projeto, "interativo" significa que os elementos apresentados pela árvore podem ser associados às suas respectivas entradas no sistema de arquivos.

Em princípio, isso permitirá:

```text
              mouse
                │
                ▼
        ┌─────────────────┐
        │ nó da árvore    │
        └────────┬────────┘
                 │
                 ▼
        arquivo/diretório
                 │
        ┌────────┴────────┐
        ▼                 ▼
     arquivo           diretório
        │                 │
        ▼                 ▼
      abrir          expandir/
      (nano/emacs)   recolher
```

O conjunto definitivo de ações ainda será estabelecido durante o desenvolvimento.

---

## 6. Escopo inicial

O primeiro protótipo deverá investigar:

* renderização da árvore em modo interativo;
* identificação dos nós apresentados na tela;
* associação entre posição visual e caminho real;
* detecção de eventos do mouse;
* seleção de um arquivo ou diretório;
* expansão e recolhimento de diretórios;
* abertura de arquivos;
* abertura/navegação em diretórios;
* encerramento do modo interativo.

O comportamento deverá ser implementado de forma incremental.

---

## 7. Fora do escopo inicial

O projeto não pretende inicialmente:

* substituir `tree` por um file manager;
* implementar operações complexas de arquivos;
* copiar, mover ou apagar arquivos;
* editar arquivos;
* implementar um sistema completo de menus (há apenas um pequeno menu no botão direito);
* criar uma interface gráfica independente;
* transformar a saída em HTML;
* abandonar a representação textual tradicional do `tree`.

Essas funcionalidades poderão eventualmente ser discutidas, mas não fazem parte do objetivo inicial.

---

# 8. Roadmap

## M0 — Investigação do upstream

Investigar o código-fonte do `tree` e compreender sua arquitetura.

Versão de referência inicial:

```text
tree v2.1.0
© 1996 - 2022 by Steve Baker, Thomas Moore,
Francesc Rocher, Florian Sesser, Kyosuke Tokoro
```

Identificar:

```text
 argument parsing
      ↓
 tree traversal
      ↓
 output renderer
      ↓
    main()
```

Pontos principais da investigação:

* parsing dos argumentos;
* representação dos nós;
* travessia dos diretórios;
* geração da saída;
* controle de profundidade;
* tratamento de symlinks;
* filtros;
* renderer;
* possibilidade de introduzir um renderer interativo sem comprometer o renderer tradicional.

Comandos iniciais:

```bash
which tree
apt source tree
```

---

## M1 — Protótipo

Criar o primeiro protótipo:

```bash
tree --interactive exams/
```

Objetivo:

* iniciar o modo interativo;
* renderizar uma árvore;
* detectar eventos do mouse;
* identificar o nó sobre o qual o usuário está interagindo.

Neste estágio, a prioridade não é implementar todas as ações, mas validar a arquitetura da interação.

---

## M2 — Interação com o mouse

Implementar a interação básica:

```text
mouse
  │
  ├── movimento
  ├── identificação do nó
  └── clique
```

Investigar:

* mouse over;
* seleção;
* clique;
* duplo clique, se necessário;
* posição do cursor;
* correspondência entre coordenada da tela e nó da árvore.

---

## M3 — Comportamento da árvore

Implementar o estado visual:

```text
▾ diretório/
  ├── arquivo
  └── arquivo

▸ diretório/
```

Onde:

```text
▾ = expandido
▸ = recolhido
```

O usuário deverá poder interagir com diretórios através do mouse para expandi-los ou recolhê-los.

---

## M4 — Ações

Investigar ações associadas aos elementos selecionados.

Inicialmente:

```text
arquivo      → abrir
diretório    → expandir/recolher
```

O mecanismo utilizado para "abrir" um arquivo ainda deverá ser definido.

A implementação deverá evitar acoplar o `tree` a aplicações específicas.

---

## M5 — Compatibilidade e testes

Testar o comportamento em diferentes condições.

### Terminal

* terminal pequeno;
* terminal grande;
* redimensionamento do terminal.

### Sistema de arquivos

* diretório vazio;
* diretórios muito grandes;
* milhares de arquivos;
* arquivos com espaços;
* nomes Unicode;
* symlinks;
* permissões restritivas;
* arquivos inexistentes durante a interação.

### Opções do `tree`

Verificar compatibilidade com, entre outras:

```text
-L
-d
--dirsfirst
--gitignore
```

Também deverão ser identificadas outras opções que possam interferir na renderização ou na identificação dos nós.

---

## M6 — Avaliação arquitetural

Após o protótipo funcional, avaliar:

* quantidade de código necessária;
* impacto no código original;
* separação entre traversal e rendering;
* manutenção da compatibilidade;
* dependências adicionais;
* portabilidade;
* comportamento em diferentes terminais.

Este marco é importante para determinar se a abordagem é adequada para uma futura contribuição ao projeto original.

---

## M7 — Upstream

Caso o protótipo demonstre viabilidade:

```text
 GitHub
    ↓
 issue / proposal
    ↓
 discussão
    ↓
 refinamento
    ↓
 patch
    ↓
 upstream
```

A intenção é discutir a funcionalidade com os mantenedores antes de propor uma alteração extensa.

O projeto deverá evitar assumir antecipadamente que a implementação será aceita.

---

## M8 — Debian

Caso a funcionalidade seja incorporada ao upstream, investigar posteriormente:

```text
 upstream
    ↓
 release
    ↓
 Debian
    ↓
 pacote tree
```

A integração com o Debian é uma etapa posterior e dependerá da evolução do upstream.

---

# 9. Arquitetura conceitual

A hipótese inicial é separar claramente três responsabilidades:

```text
                 ┌──────────────────┐
                 │ Argument Parsing │
                 └────────┬─────────┘
                          │
                          ▼
                 ┌──────────────────┐
                 │ Tree Traversal   │
                 └────────┬─────────┘
                          │
                          ▼
              ┌───────────────────────┐
              │ Tree representation   │
              └───────────┬───────────┘
                          │
                ┌─────────┴─────────┐
                ▼                   ▼
       ┌────────────────┐  ┌──────────────────┐
       │ Normal Output  │  │ Interactive      │
       │ Renderer       │  │ Renderer         │
       └────────────────┘  └────────┬─────────┘
                                    │
                                    ▼
                                  Mouse
```

O M0 confirmou que esta arquitetura é viável, com uma diferença: no modo interativo, a leitura de cada diretório acontece no momento do clique, e não antes do renderer.

Ver [`docs/M0_CONCLUSOES.org`](docs/M0_CONCLUSOES.org).

---

# 10. Compatibilidade com o `tree`

Uma das principais preocupações do projeto é evitar regressões.

O comportamento normal:

```bash
tree
```

deverá continuar produzindo a saída tradicional.

O comportamento interativo será explicitamente solicitado:

```bash
tree --interactive
```

Assim:

```text
tree
 │
 └── saída tradicional

tree --interactive
 │
 └── saída interativa
```

A funcionalidade deverá ser tratada como uma capacidade adicional.

---

# 11. Dependências e portabilidade

A implementação deverá considerar cuidadosamente as características dos terminais Unix/Linux.

Antes de introduzir novas dependências, será necessário investigar:

* capacidades do terminal;
* suporte a mouse;
* sequências de escape;
* redimensionamento;
* compatibilidade com terminais comuns;
* interação com multiplexadores como `tmux`;
* comportamento via SSH.

O objetivo inicial é manter a solução o mais próxima possível do ambiente de terminal em que o `tree` normalmente opera.

---

# 12. Desenvolvimento

O desenvolvimento será incremental.

A regra geral será:

```text
 investigar
    ↓
 prototipar
    ↓
 validar
    ↓
 testar
    ↓
 refinar
```

Antes de modificar significativamente o código original, deve-se compreender o fluxo atual do `tree`.

Particularmente, deve-se evitar uma reescrita prematura do programa.

---

# 13. Questões em aberto

Algumas decisões serão deliberadamente deixadas para a fase de investigação.

### Interação

Decidido no M0: um clique em um diretório abre ou fecha apenas aquele diretório, um nível por vez; um duplo clique em um arquivo de texto o abre no editor (`$VISUAL` ou `$EDITOR`); o nome sob o mouse recebe um fundo colorido, como no Emacs.

### Renderização

Decidido no M0: sem `--interactive`, a listagem tradicional não é alterada; linhas maiores que a tela são cortadas na largura do terminal.

### Terminal

* Quais terminais serão suportados?
* Como lidar com SSH e `screen`? (ainda não testados)

### Arquivos

Decidido no M4: o `tree` nunca executa os arquivos; o menu do botão direito abre qualquer arquivo com o programa padrão (`xdg-open`); no editor, binários e arquivos sem permissão não são abertos, e o motivo aparece na última linha.

### Navegação por teclado

A navegação por teclado **não faz parte do requisito inicial**, mas poderá ser considerada posteriormente como uma funcionalidade complementar.

---

# 14. Critérios para o primeiro protótipo

O M1 poderá ser considerado bem-sucedido quando for possível executar:

```bash
tree --interactive exams/
```

e:

1. visualizar a árvore;
2. mover o mouse sobre seus elementos;
3. identificar o elemento correspondente;
4. clicar em um elemento;
5. demonstrar que o programa sabe qual arquivo ou diretório foi selecionado.

A expansão/recolhimento e as ações sobre arquivos serão consideradas etapas posteriores.

---

# 15. Status

**Projeto em fase de investigação e prototipação.**

Estado atual:

```text
[M0] Investigação do upstream     ✓
[M1] Protótipo                    ✓
[M2] Mouse interaction            ✓
[M3] Tree state                   ✓
[M4] File actions                 ✓
[M5] Compatibility tests          ← atual
[M6] Architectural evaluation     ☐
[M7] Upstream proposal            ☐
[M8] Debian                       ☐
```

---

# 16. Licença

O `tree` é distribuído sob a GPL, versão 2 ou posterior (`strverscmp.c` sob a LGPL, versão 2.1 ou posterior). O código derivado dele deverá manter a GPL.

O código do `tree` 2.3.2 está em [`tree/`](tree/), com a licença em [`tree/LICENSE`](tree/LICENSE).

---

# 17. Upstream

O projeto original `tree` deverá ser tratado como a referência principal para a implementação.

A intenção não é simplesmente criar uma implementação independente e incompatível, mas investigar uma possível evolução que possa, eventualmente, ser apresentada aos mantenedores do projeto original.

O fluxo pretendido é:

```text
 estudo do código
       ↓
   protótipo
       ↓
   validação
       ↓
    proposta
       ↓
 discussão upstream
       ↓
     patch
       ↓
 eventual incorporação
```

**Nenhuma decisão sobre aceitação upstream é presumida neste projeto.**

---

## 18. Ideia central

Em uma frase:

> **Manter o `tree` como árvore, mas tornar seus nós interativos através do mouse.**

A inspiração é a experiência do **Dired do Emacs**: a estrutura textual permanece no centro da interface, mas deixa de ser apenas uma representação passiva do sistema de arquivos.
