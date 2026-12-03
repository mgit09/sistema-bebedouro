# Bebedouro Automatizado para Gatos

Bebedouro automatizado para gatos baseado em ESP32. O sistema monitora a qualidade da água (TDS e pH), os níveis dos reservatórios e a presença do gato, e realiza circulação e troca de água automaticamente com três bombas. Um painel web hospedado no próprio ESP32 mostra o estado do sistema em tempo real.

Projeto desenvolvido em grupo na disciplina de Laboratório de Sistemas I.

## Como o sistema funciona

- Três reservatórios de água: **água limpa**, **bebedouro** (onde o gato bebe) e **água suja**.
- Três bombas: reposição (envia água limpa para o bebedouro), descarte (envia água suja do bebedouro para descarte) e circulação (circula água do bebedouro).
- A troca de água é controlada por uma máquina de estados: `NORMAL`, `AGUARDANDO`, `DESCARTANDO` e `REABASTECENDO`.
- O ESP32 cria a própria rede Wi-Fi e serve uma página com as leituras dos sensores além de comandos para testes.

<p align="center">
  <img src="latex/imagens/diagramas/estados-e-modos.png" alt="Diagrama de Estados" width="600">
  <br>
  <sub>Diagrama de estados e modos de operação do sistema.</sub>
</p>

A lógica completa implementada está documentada em [`docs/`](docs/).

## Hardware

| Item | Função |
|---|---|
| ESP32 DevKitC (ESP32-WROOM) | Controlador |
| Sensor TDS (TDS Meter V1.0) | Sólidos dissolvidos na água |
| Sensor de pH (PH-4502C) | Acidez da água |
| Sensor ultrassônico HC-SR04 | Presença do gato |
| 4 sensores de nível (mini boia) | Níveis mínimo e máximo dos reservatórios |
| 3 bombas de água JT100 | Circulação, reposição e descarte |
| Fonte 12V, 3A + módulo LM2596 | Alimentação (reguladores de 5 V e 3,3 V) |

O resumo da pinagem do ESP32 em [`docs/pinagem_esp32.txt`](docs/pinagem_esp32.txt).

## Estrutura do repositório

```
sistema-bebedouro/
│
├── .vscode/
│   └── settings.json                   # Configurações Latex Workshop
│
├── docs/
│   ├── logica_esp32.txt                # Lógica completa do ESP implementada no bebedouro.ino
│   ├── pinagem_esp32.txt               # Pinagem do ESP32 DEVKIT C
│   └── roteiro_testes.txt              # Roteiro de testes para o bebedouro.ino
│
├── firmware/
│   ├── bebedouro/                      # Implementação do sistema completo
│   └── testes-individuais/             # Testes isolados de bombas e sensores
│
├── latex/                              # Latex do relatório
│   ├── build/                          # Relatório em *.pdf gerado
│   ├── imagens/                        # Esquemáticos, diagramas, fotos
│   ├── topicos/
│   ├── main.tex
│   └── referencias.bib       
│
├── .gitignore
├── LICENSE
└── README.md
```

## Como rodar os códigos no ESP

Os códigos (`.ino`) foram feitos e testados na **Arduino IDE**.

1. Instalar a [Arduino IDE](https://www.arduino.cc/en/software).
2. Abrir o **Gerenciador de Placas** e instalar o pacote **esp32** (da Espressif Systems).
3. Selecionar a placa **ESP32 Dev Module** e a porta serial correta.
4. Abrir o arquivo `.ino` dentro da pasta do sketch.
5. Compilar o código, fazer o upload e abrir o **Monitor Serial** em **115200 baud**.

### Painel web

1. Com o código `bebedouro/bebedouro.ino` no ESP, conecte a rede Wi-Fi criada (nome `bebedouro-gatos`).
2. Abra o link `http://192.168.4.1` no navegador.

<p align="center">
  <img src="latex/imagens/fotos/print_pagina_web.png" alt="Página web" width="600">
  <br>
  <sub>Página web do sistema para monitoramento e testes.</sub>
</p>

## Como compilar o relatório LaTeX

O relatório do projeto está na pasta [`latex/`](latex/) e pode ser editado utilizando a extensão **LaTeX Workshop** do VS Code.

### Pré-requisitos

1. Instalar a extensão [LaTeX Workshop](https://marketplace.visualstudio.com/items?itemName=James-Yu.latex-workshop).
2. Instalar uma distribuição LaTeX:
   - [TeX Live](https://www.tug.org/texlive/) (recomendado).
   - [MiKTeX](https://miktex.org/) (alternativa).
3. Caso utilize MiKTeX, instalar também o [Strawberry Perl](https://strawberryperl.com/), necessário para executar o `latexmk`.

### Compilação

1. Abrir o arquivo `latex/main.tex` no VS Code.
2. Ao salvar o arquivo, a compilação será realizada automaticamente.
3. O PDF gerado estará disponível em `latex/build/main.pdf`.

As configurações de compilação automática e o diretório de saída já estão definidos em `.vscode/settings.json`.

**Observação:** na primeira compilação, a distribuição LaTeX poderá instalar automaticamente alguns pacotes necessários ao relatório.

## Autores

- Arthur Mesquita
- Diogo Muzzi
- Lucas Mendes
- Mateus
- Victor Gabriel