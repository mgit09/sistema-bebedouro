// =====================================================================
//  ATENÇÃO: O SISTEMA LIGA NO "ESTADO MORTO"
//
//  Ao ligar ou reiniciar o ESP32, NADA aciona: nenhuma bomba liga e a
//  lógica de troca fica parada. Os sensores continuam sendo lidos e
//  aparecem no Monitor Serial, para você conferir tudo antes.
//
//    1  + Enter  = INICIAR (sai do estado morto, a lógica começa a valer)
//    0  + Enter  = ESTADO MORTO (desliga todas as bombas e para a lógica)
//    2  + Enter  = MODO MANUAL (testa uma bomba por vez, por 5 segundos)
//
//  Sempre que mandar 1, a lógica recomeça do zero (estado NORMAL).
// =====================================================================
//
// cenário de teste: ESP32 com Monitor Serial e página web local via Wi-Fi
// Monitor Serial em 115200 baud (qualquer final de linha serve)
//
// comandos:
//   1   inicia o sistema (sai do estado morto)
//   0   estado morto (para tudo e desliga as bombas)
//   2   modo manual (a= bomba1, s= bomba2, d= bomba3; cada acionamento dura 5 s)
//   x   desliga todas as bombas (disponível somente no modo manual)
//   p   liga/desliga a participação do pH na decisão de trocar a água
//       (padrão: DESLIGADA, o pH só é lido e mostrado; só o TDS decide)
//   i   inverte a lógica das boias (sinal em nível alto <-> nível baixo)
//   @sim SENSOR on|off       ativa/desativa simulação (tds, ph, gato, bebMin, bebMax, aguaSuja, aguaLimpa)
//   @valor SENSOR VALOR      define valor simulado (tds=ppm, ph, gato=cm; boias=1 fechada/0 aberta)
//   ?   mostra esta lista e o estado
//
// sensores: TDS, pH, ultrassônico de presença e as 4 boias; cada um pode usar leitura real ou simulada
//
// LÓGICA SEGUIDA (sinal presente = a condição descrita está ocorrendo):
//
//   boias do bebedouro (min = snivel_beb_min, max = snivel_beb_max):
//     as duas abertas ........ nível intermediário (normal)
//     só min fechada ......... nível no mínimo
//     só max fechada ......... bebedouro cheio
//     as duas fechadas ....... INCOERENTE (erro): desliga todas as bombas e não liga nenhuma
//                              até voltar a ficar coerente
//
//   circulação (bomba3):  gato presente por 5 s liga; ausente por 5 s desliga;
//                         só no estado NORMAL e com bebedouro acima do mínimo
//   reposição (bomba1):   NORMAL com bebedouro no mínimo, ou REABASTECENDO sem o bebedouro cheio,
//                         com água limpa disponível (snivel_agua_limpa aberta);
//                         para quando o bebedouro enche ou a água limpa acaba
//   medição de qualidade: só com bebedouro acima do mínimo, sem bloqueio pós-troca,
//                         gato ausente e todas as bombas desligadas há 10 s;
//                         mede TDS e pH alternados, 1 a cada 2 s
//   pedido de troca:      TDS > 120 ppm (ou pH fora de 6,0 a 8,5, se o pH participar)
//                         por 15 s seguidos, no estado NORMAL: vira AGUARDANDO
//   descarte (bomba2):    AGUARDANDO ou DESCARTANDO, gato ausente por 6 s, bebedouro acima do mínimo,
//                         água suja não cheia (snivel_agua_suja aberta); vira DESCARTANDO;
//                         para quando a água suja enche ou o bebedouro chega ao mínimo
//   fim do descarte:      bebedouro no mínimo em AGUARDANDO ou DESCARTANDO vira REABASTECENDO
//   fim da troca:         bebedouro cheio em REABASTECENDO vira NORMAL, bloqueia a medição por 60 s
//                         e apaga TDS e pH (sem leitura)
//
//   proteção das bombas:  bomba ligada sem parar além do tempo máximo é desligada e fica em PAUSA
//                         FORÇADA por alguns segundos (aviso no Monitor Serial); depois a lógica
//                         pode ligá-la de novo se as condições continuarem valendo
//
// só o ESP32 e o notebook são necessários: as bombas podem ficar desconectadas
// (os MOSFETs são acionados do mesmo jeito e o Monitor Serial mostra qual bomba estaria ligada)

#include <Arduino.h>
#include <math.h>
#include <stdlib.h>
#include <esp_system.h>
#include <WiFi.h>
#include <WebServer.h>
#include "pagina_bebedouro.h"

WebServer servidorWeb(80);

// ===============================================================
// pinos (conforme a placa 2)
// ===============================================================

// sensores analógicos (ADC1)
const int PINO_SENSOR_PH = 36;
const int PINO_SENSOR_TDS = 34;

// sensor ultrassônico de presença
const int PINO_ULTRASSONICO_GATILHO = 32;
const int PINO_ULTRASSONICO_ECO = 33;

// gates dos MOSFETs das bombas
const int PINO_MOSFET_BOMBA1_REPOSICAO = 25;
const int PINO_MOSFET_BOMBA2_DESCARTE = 26;
const int PINO_MOSFET_BOMBA3_CIRCULACAO = 27;

// sensores de nível (boias)
const int PINO_SNIVEL_BEB_MAX = 18;
const int PINO_SNIVEL_BEB_MIN = 19;
const int PINO_SNIVEL_AGUA_SUJA = 23;    // escrito R2 na placa
const int PINO_SNIVEL_AGUA_LIMPA = 21;   // escrito R3 na placa

// ===============================================================
// parâmetros ajustáveis
// ===============================================================

// nível lógico que liga o MOSFET da bomba (IRL540N, canal N: nível alto liga)
const int NIVEL_LOGICO_BOMBA_LIGADA = HIGH;

// qualidade da água
const float LIMITE_TDS_EM_PPM = 130.0;
const float PH_MINIMO_ACEITAVEL = 6.0;
const float PH_MAXIMO_ACEITAVEL = 8.5;

// calibração do pH com 2 pontos (pH 7,20 a 2,622 V e pH 6,20 a 2,688 V)
// o sensor de pH está descalibrado: por isso ele não decide a troca por padrão
const float INCLINACAO_DA_CALIBRACAO_DO_PH = -15.04;
const float DESLOCAMENTO_DA_CALIBRACAO_DO_PH = 46.63;

// temperatura usada na compensação do TDS (não há sensor de temperatura)
const float TEMPERATURA_DA_AGUA_EM_CELSIUS = 22.0;

// presença do gato
const float DISTANCIA_MAXIMA_DE_PRESENCA_EM_CENTIMETROS = 30.0;    // distância máxima (em cm) para considerar o gato presente no bebedouro
const float DISTANCIA_SEM_ECO_EM_CENTIMETROS = 400.0;              // valor padrão (em cm) assumido quando o sensor falha ou não recebe eco
const unsigned long TEMPO_LIMITE_DO_ECO_EM_MICROSSEGUNDOS = 25000; // tempo limite de espera (25 ms) para a leitura não travar o loop
const unsigned long INTERVALO_ENTRE_LEITURAS_DE_PRESENCA_MS = 100; // intervalo (em ms) entre cada disparo do sensor ultrassônico
const int LEITURAS_SEGUIDAS_PARA_CONFIRMAR_PRESENCA = 3;           // leituras seguidas iguais para confirmar a presença/ausência (filtro de ruído)

// tempos da lógica
const unsigned long TEMPO_DE_PRESENCA_PARA_CIRCULAR_MS = 3000;         // tempo mínimo de presença (contínuo) para ligar a circulação de água no bebedouro
const unsigned long TEMPO_DE_AUSENCIA_PARA_PARAR_CIRCULACAO_MS = 3000; // tempo mínimo de ausência contínua para desligar a circulação de água no bebedouro
const unsigned long TEMPO_DE_AUSENCIA_PARA_DESCARTAR_MS = 5000;        // tempo contínuo sem presença detectada para liberar o descarte de água, se necessário
const unsigned long TEMPO_BOMBAS_DESLIGADAS_PARA_MEDIR_MS = 5000;      // tempo de espera com todas as bombas desligadas para permitir leituras estáveis de tds/ph
const unsigned long TEMPO_DE_CONFIRMACAO_DE_QUALIDADE_RUIM_MS = 6000;  // evita falsos alarmes causados por picos momentâneos na leitura de tds/ph
const unsigned long TEMPO_DE_ESTABILIZACAO_APOS_TROCA_MS = 15000;      // evitar considerar leituras de tds/ph logo após uma troca (água agitada / não homogênea)
const unsigned long INTERVALO_ENTRE_MEDICOES_DE_QUALIDADE_MS = 1000;   // lê tds, depois ph. tds, ph, ... e assim por diante, alternando

// filtro das boias: o sinal precisa ficar estável por esse tempo para valer
const unsigned long TEMPO_DE_ESTABILIDADE_DA_BOIA_MS = 1000; // 1 segundo

// proteção das bombas: tempo máximo ligada sem parar e pausa forçada depois disso
const unsigned long TEMPO_MAXIMO_BOMBA1_MS = 20000;    // bomba de reposição
const unsigned long TEMPO_MAXIMO_BOMBA2_MS = 20000;    // bomba de descarte
const unsigned long TEMPO_MAXIMO_BOMBA3_MS = 30000;    // bomba de circulação
const unsigned long PAUSA_FORCADA_DA_BOMBA_MS = 7000;  // tempo de pausa forçada
const unsigned long TEMPO_TESTE_MANUAL_MS = 5000;      // cada teste manual dura 5 segundos

// amostragem dos sensores analógicos
const int QUANTIDADE_DE_AMOSTRAS = 20;
const int AMOSTRAS_DESCARTADAS_EM_CADA_EXTREMO = 4;
const unsigned long PAUSA_ENTRE_AMOSTRAS_MS = 10;

// resumo periódico no Monitor Serial
const unsigned long INTERVALO_DO_RESUMO_MS = 3000;

// ===============================================================
// tipos e variáveis globais
// ===============================================================

enum EstadoDaTroca {
  ESTADO_NORMAL = 0,
  ESTADO_AGUARDANDO = 1,
  ESTADO_DESCARTANDO = 2,
  ESTADO_REABASTECENDO = 3
};

struct Bomba {
  const char* nome;
  int pinoDoMosfet;
  unsigned long tempoMaximoLigadaMs;
  bool ligada;
  unsigned long instanteDeLigamentoMs;
  bool emPausaForcada;
  unsigned long fimDaPausaForcadaMs;
};

Bomba bomba1_reposicao = {"bomba1 (reposição)", PINO_MOSFET_BOMBA1_REPOSICAO, TEMPO_MAXIMO_BOMBA1_MS, false, 0, false, 0};
Bomba bomba2_descarte = {"bomba2 (descarte)", PINO_MOSFET_BOMBA2_DESCARTE, TEMPO_MAXIMO_BOMBA2_MS, false, 0, false, 0};
Bomba bomba3_circulacao = {"bomba3 (circulação)", PINO_MOSFET_BOMBA3_CIRCULACAO, TEMPO_MAXIMO_BOMBA3_MS, false, 0, false, 0};

Bomba* todasAsBombas[3] = {&bomba1_reposicao, &bomba2_descarte, &bomba3_circulacao};

struct Boia {
  const char* nome;
  int pino;
  bool comSinal;                       // estado já filtrado (true = contato fechado)
  bool leituraBruta;                   // última leitura, ainda sem filtro
  unsigned long instanteDaMudancaMs;   // quando a leitura bruta mudou pela última vez
  bool simulada;                       // usa valor informado pelo usuário em vez do GPIO
  bool valorSimulado;                  // true = fechada/com sinal; false = aberta/sem sinal
};

Boia snivel_beb_max = {"snivel_beb_max", PINO_SNIVEL_BEB_MAX, false, false, 0, false, false};
Boia snivel_beb_min = {"snivel_beb_min", PINO_SNIVEL_BEB_MIN, false, false, 0, false, false};
Boia snivel_agua_suja = {"snivel_agua_suja", PINO_SNIVEL_AGUA_SUJA, false, false, 0, false, false};
Boia snivel_agua_limpa = {"snivel_agua_limpa", PINO_SNIVEL_AGUA_LIMPA, false, false, 0, false, false};

Boia* todasAsBoias[4] = {&snivel_beb_max, &snivel_beb_min, &snivel_agua_suja, &snivel_agua_limpa};

// nível lógico lido quando a boia envia sinal (contato fechado) 
// // padrão: nível baixo, com pull-up interno 
int nivelLogicoComSinal = LOW;
bool boiasDoBebedouroIncoerentes = false;

// o sistema liga no estado morto
bool sistemaAtivo = false;
bool modoManual = false;
Bomba* bombaEmTesteManual = nullptr;
unsigned long instanteInicioTesteManualMs = 0;

EstadoDaTroca estadoDaTroca = ESTADO_NORMAL;

// Simulação independente por sensor (desativada por padrão = leitura física).
bool gatoSimulado = false;
float distanciaSimuladaDoGatoEmCentimetros = DISTANCIA_SEM_ECO_EM_CENTIMETROS;
bool tdsSimulado = false;
float tdsSimuladoEmPpm = 80.0;
bool phSimulado = false;
float phSimuladoValor = 7.2;

// presença do gato
float distanciaDoGatoEmCentimetros = DISTANCIA_SEM_ECO_EM_CENTIMETROS;
bool gatoPresente = false;
int leiturasSeguidasDiferentes = 0;
unsigned long instanteDaUltimaMudancaDePresencaMs = 0;
unsigned long instanteDaUltimaLeituraDePresencaMs = 0;

// qualidade da água
float tdsEmPpm = 0;
bool tdsValido = false;
float ph = 0;
bool phValido = false;
bool phParticipaDaDecisao = false;
bool proximaMedicaoEhTds = true;
unsigned long instanteDaUltimaMedicaoMs = 0;
unsigned long instanteDoInicioDaQualidadeRuimMs = 0;
bool qualidadeRuimEmAnalise = false;
bool bloqueioPosTrocaAtivo = false;
unsigned long instanteDoFimDaTrocaMs = 0;
unsigned long instanteDaUltimaBombaLigadaMs = 0;
bool leituraDeQualidadePermitida = false;

unsigned long instanteDoUltimoResumoMs = 0;

// controle de pausa das mensagens no terminal 
bool terminalPausado = false;

// Buffer para comandos de simulação digitados como linha no Monitor Serial (@sim / @valor).
String bufferComandoTexto = "";
bool recebendoComandoTexto = false;

// Histórico curto de eventos para a página web (mais recentes primeiro na API).
const int QUANTIDADE_EVENTOS_WEB = 20;
String eventosWeb[QUANTIDADE_EVENTOS_WEB];
int indiceEventoWeb = 0;
int quantidadeEventosWeb = 0;

// ===============================================================
// utilidades
// ===============================================================

/*
  Escreve um evento no Monitor Serial com o instante em segundos
  Argumentos:
    texto: descrição do evento
*/
void registrarEvento(const String& texto) {
  String evento = "[" + String(millis() / 1000.0, 1) + " s] " + texto;
  eventosWeb[indiceEventoWeb] = evento;
  indiceEventoWeb = (indiceEventoWeb + 1) % QUANTIDADE_EVENTOS_WEB;
  if (quantidadeEventosWeb < QUANTIDADE_EVENTOS_WEB) quantidadeEventosWeb++;
  if (!terminalPausado) Serial.println(evento);
}

/*
  Retorna o nome do estado da troca de água em texto
  Argumentos:
    estado: estado a ser convertido
*/
const char* nomeDoEstado(EstadoDaTroca estado) {
  switch (estado) {
    case ESTADO_AGUARDANDO:
      return "AGUARDANDO";
    case ESTADO_DESCARTANDO:
      return "DESCARTANDO";
    case ESTADO_REABASTECENDO:
      return "REABASTECENDO";
    default:
      return "NORMAL";
  }
}

/*
  Traduz o motivo do último reinício do ESP32 para texto
  Argumentos:
    motivo: código devolvido por esp_reset_reason()
*/
const char* descreverMotivoDoReinicio(esp_reset_reason_t motivo) {
  switch (motivo) {
    case ESP_RST_POWERON:
      return "ligado na energia";
    case ESP_RST_EXT:
      return "botão EN (reset externo)";
    case ESP_RST_SW:
      return "reinício por software";
    case ESP_RST_PANIC:
      return "erro no programa (panic)";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:
      return "watchdog (programa travado)";
    case ESP_RST_BROWNOUT:
      return "QUEDA DE TENSÃO (brownout)";
    default:
      return "outro motivo";
  }
}

// ===============================================================
// leitura dos sensores
// ===============================================================

/*
  Configura o resistor interno das boias conforme a lógica escolhida
  Sinal em nível alto usa pull-down; sinal em nível baixo usa pull-up
*/
void configurarPinosDasBoias() {
  int modoDoPino = (nivelLogicoComSinal == HIGH) ? INPUT_PULLDOWN : INPUT_PULLUP;
  for (int indice = 0; indice < 4; indice++) {
    pinMode(todasAsBoias[indice]->pino, modoDoPino);
  }
}

/*
  Lê uma boia com filtro de estabilidade e registra quando ela muda
  Argumentos:
    boia: boia a ser atualizada
*/
void atualizarBoia(Boia& boia) {
  unsigned long agoraMs = millis();

  if (boia.simulada) {
    if (boia.comSinal != boia.valorSimulado) {
      boia.comSinal = boia.valorSimulado;
      boia.leituraBruta = boia.valorSimulado;
      boia.instanteDaMudancaMs = agoraMs;
      registrarEvento(String("Boia ") + boia.nome + " simulada: " + (boia.comSinal ? "FECHADA (com sinal)" : "ABERTA (sem sinal)"));
    }
    return;
  }

  bool leituraAgora = (digitalRead(boia.pino) == nivelLogicoComSinal);

  if (leituraAgora != boia.leituraBruta) {
    boia.leituraBruta = leituraAgora;
    boia.instanteDaMudancaMs = agoraMs;
  }

  bool estavelPorTempoSuficiente = (agoraMs - boia.instanteDaMudancaMs) >= TEMPO_DE_ESTABILIDADE_DA_BOIA_MS;
  if (boia.comSinal != boia.leituraBruta && estavelPorTempoSuficiente) {
    boia.comSinal = boia.leituraBruta;
    registrarEvento(
      String("Boia ") + boia.nome + " (GPIO" + boia.pino + "): " + (boia.comSinal ? "FECHADA (com sinal)" : "ABERTA (sem sinal)")
    );
  }
}

/*
  Lê as quatro boias e avisa quando as duas do bebedouro ficam incoerentes (as duas fechadas)
*/
void lerNiveis() {
  for (int indice = 0; indice < 4; indice++) {
    atualizarBoia(*todasAsBoias[indice]);
  }

  bool incoerentesAgora = snivel_beb_min.comSinal && snivel_beb_max.comSinal;
  if (incoerentesAgora != boiasDoBebedouroIncoerentes) {
    boiasDoBebedouroIncoerentes = incoerentesAgora;
    registrarEvento(
      incoerentesAgora
        ? "ERRO: as duas boias do bebedouro estão fechadas (incoerente). Bombas bloqueadas."
        : "Boias do bebedouro voltaram a ficar coerentes"
    );
  }
}

/*
  Mede a distância do ultrassônico em centímetros
  Retorna DISTANCIA_SEM_ECO_EM_CENTIMETROS quando nenhum eco volta
*/
float medirDistanciaEmCentimetros() {
  // pulso de 10 microssegundos no gatilho
  digitalWrite(PINO_ULTRASSONICO_GATILHO, LOW);
  delayMicroseconds(2);
  digitalWrite(PINO_ULTRASSONICO_GATILHO, HIGH);
  delayMicroseconds(10);
  digitalWrite(PINO_ULTRASSONICO_GATILHO, LOW);

  // duração do eco (zero quando estoura o tempo limite)
  unsigned long duracaoDoEcoEmMicrossegundos = pulseIn(
    PINO_ULTRASSONICO_ECO,
    HIGH,
    TEMPO_LIMITE_DO_ECO_EM_MICROSSEGUNDOS
  );

  if (duracaoDoEcoEmMicrossegundos == 0) {
    return DISTANCIA_SEM_ECO_EM_CENTIMETROS;
  }

  // velocidade do som: 0,0343 cm por microssegundo, ida e volta
  return duracaoDoEcoEmMicrossegundos * 0.0343 / 2.0;
}

/*
  Atualiza a presença do gato a cada intervalo fixo e guarda quando ela mudou
  A presença só muda depois de algumas leituras seguidas indicando a mudança
*/
void atualizarPresencaDoGato() {
  unsigned long agoraMs = millis();

  if (gatoSimulado) {
    distanciaDoGatoEmCentimetros = distanciaSimuladaDoGatoEmCentimetros;
    bool presencaSimulada = distanciaDoGatoEmCentimetros < DISTANCIA_MAXIMA_DE_PRESENCA_EM_CENTIMETROS;
    if (presencaSimulada != gatoPresente) {
      gatoPresente = presencaSimulada;
      instanteDaUltimaMudancaDePresencaMs = agoraMs;
      leiturasSeguidasDiferentes = 0;
      registrarEvento(String("Presença do gato simulada: ") + (gatoPresente ? "PRESENTE" : "AUSENTE") + " (" + String(distanciaDoGatoEmCentimetros, 1) + " cm)");
    }
    instanteDaUltimaLeituraDePresencaMs = agoraMs;
    return;
  }

  if (agoraMs - instanteDaUltimaLeituraDePresencaMs < INTERVALO_ENTRE_LEITURAS_DE_PRESENCA_MS) {
    return;
  }
  instanteDaUltimaLeituraDePresencaMs = agoraMs;

  distanciaDoGatoEmCentimetros = medirDistanciaEmCentimetros();
  bool presencaAgora = distanciaDoGatoEmCentimetros < DISTANCIA_MAXIMA_DE_PRESENCA_EM_CENTIMETROS;

  if (presencaAgora == gatoPresente) {
    leiturasSeguidasDiferentes = 0;
    return;
  }

  leiturasSeguidasDiferentes++;
  if (leiturasSeguidasDiferentes >= LEITURAS_SEGUIDAS_PARA_CONFIRMAR_PRESENCA) {
    gatoPresente = presencaAgora;
    instanteDaUltimaMudancaDePresencaMs = agoraMs;
    leiturasSeguidasDiferentes = 0;

    registrarEvento(
      String(gatoPresente ? "Presença detectada (" : "Presença sumiu (") + String(distanciaDoGatoEmCentimetros, 1) + " cm)"
    );
  }
}

/*
  Informa se o gato está presente continuamente há pelo menos o tempo informado
  Argumentos:
    tempoMinimoMs: tempo mínimo de presença contínua
*/
bool presencaPorPeloMenos(unsigned long tempoMinimoMs) {
  return gatoPresente && (millis() - instanteDaUltimaMudancaDePresencaMs >= tempoMinimoMs);
}

/*
  Informa se o gato está ausente continuamente há pelo menos o tempo informado
  Argumentos:
    tempoMinimoMs: tempo mínimo de ausência contínua
*/
bool ausenciaPorPeloMenos(unsigned long tempoMinimoMs) {
  return !gatoPresente && (millis() - instanteDaUltimaMudancaDePresencaMs >= tempoMinimoMs);
}

/*
  Lê um pino analógico várias vezes e devolve a tensão em volts
  Ordena as amostras, descarta as extremas e faz a média das centrais
  Argumentos:
    pino: pino analógico (ADC1) a ser lido
*/
float lerTensaoFiltradaEmVolts(int pino) {
  float amostras[QUANTIDADE_DE_AMOSTRAS];

  // coleta as amostras (analogReadMilliVolts já compensa a curva de fábrica do ESP32)
  for (int indice = 0; indice < QUANTIDADE_DE_AMOSTRAS; indice++) {
    amostras[indice] = analogReadMilliVolts(pino) / 1000.0;
    delay(PAUSA_ENTRE_AMOSTRAS_MS);
  }

  // ordena em ordem crescente para eliminar picos de ruído
  for (int primeiro = 0; primeiro < QUANTIDADE_DE_AMOSTRAS - 1; primeiro++) {
    for (int segundo = primeiro + 1; segundo < QUANTIDADE_DE_AMOSTRAS; segundo++) {
      if (amostras[primeiro] > amostras[segundo]) {
        float auxiliar = amostras[primeiro];
        amostras[primeiro] = amostras[segundo];
        amostras[segundo] = auxiliar;
      }
    }
  }

  // média das amostras centrais
  float soma = 0;
  int quantidadeUsada = QUANTIDADE_DE_AMOSTRAS - 2 * AMOSTRAS_DESCARTADAS_EM_CADA_EXTREMO;
  for (int indice = AMOSTRAS_DESCARTADAS_EM_CADA_EXTREMO; indice < QUANTIDADE_DE_AMOSTRAS - AMOSTRAS_DESCARTADAS_EM_CADA_EXTREMO; indice++) {
    soma += amostras[indice];
  }

  return soma / quantidadeUsada;
}

/*
  Converte a tensão do sensor de pH em valor de pH usando a calibração de 2 pontos
  Argumentos:
    tensaoEmVolts: tensão filtrada lida no sensor
*/
float calcularPhPelaTensao(float tensaoEmVolts) {
  return INCLINACAO_DA_CALIBRACAO_DO_PH * tensaoEmVolts + DESLOCAMENTO_DA_CALIBRACAO_DO_PH;
}

/*
  Converte a tensão do sensor TDS em ppm com a fórmula padrão do módulo TDS Meter V1.0
  Argumentos:
    tensaoEmVolts: tensão filtrada lida no sensor
*/
float calcularTdsPelaTensao(float tensaoEmVolts) {
  // compensação pela temperatura da água
  float coeficienteDeCompensacao = 1.0 + 0.02 * (TEMPERATURA_DA_AGUA_EM_CELSIUS - 25.0);
  float tensaoCompensada = tensaoEmVolts / coeficienteDeCompensacao;

  // polinômio de condutividade para ppm
  float tensaoAoQuadrado = tensaoCompensada * tensaoCompensada;
  float tensaoAoCubo = tensaoAoQuadrado * tensaoCompensada;
  return (133.42 * tensaoAoCubo - 255.86 * tensaoAoQuadrado + 857.39 * tensaoCompensada) * 0.5;
}

// ===============================================================
// bombas
// ===============================================================

/*
  Informa se alguma das bombas está ligada
*/
bool algumaBombaEstaLigada() {
  return bomba1_reposicao.ligada || bomba2_descarte.ligada || bomba3_circulacao.ligada;
}

/*
  Informa se todas as bombas estão desligadas há pelo menos o tempo informado
  Argumentos:
    tempoMinimoMs: tempo mínimo com todas as bombas desligadas
*/
bool bombasDesligadasPorPeloMenos(unsigned long tempoMinimoMs) {
  return !algumaBombaEstaLigada() && (millis() - instanteDaUltimaBombaLigadaMs >= tempoMinimoMs);
}

/*
  Informa se a bomba pode ligar agora (não está em pausa forçada)
  Quando a pausa termina, registra o fim dela
  Argumentos:
    bomba: bomba a ser verificada
*/
bool bombaPodeLigar(Bomba& bomba) {
  if (bomba.emPausaForcada) {
    if ((long)(millis() - bomba.fimDaPausaForcadaMs) >= 0) {
      bomba.emPausaForcada = false;
      registrarEvento(String("Fim da pausa forçada: ") + bomba.nome + " liberada");
    } else {
      return false;
    }
  }
  return true;
}

/*
  Liga uma bomba e guarda o instante do ligamento
  Argumentos:
    bomba: bomba a ser ligada
*/
void ligarBomba(Bomba& bomba) {
  // Intertravamento central: nunca permite duas bombas ligadas simultaneamente.
  for (int indice = 0; indice < 3; indice++) {
    Bomba* outra = todasAsBombas[indice];
    if (outra != &bomba && outra->ligada) {
      registrarEvento(String("BLOQUEADO: ") + bomba.nome + " não ligou porque " + outra->nome + " já está ligada");
      return;
    }
  }
  bomba.ligada = true;
  bomba.instanteDeLigamentoMs = millis();
  digitalWrite(bomba.pinoDoMosfet, NIVEL_LOGICO_BOMBA_LIGADA);
  registrarEvento(String("LIGOU ") + bomba.nome);
}

/*
  Desliga uma bomba
  Argumentos:
    bomba: bomba a ser desligada
*/
void desligarBomba(Bomba& bomba) {
  bomba.ligada = false;
  digitalWrite(bomba.pinoDoMosfet, !NIVEL_LOGICO_BOMBA_LIGADA);
  registrarEvento(String("desligou ") + bomba.nome);
}

/*
  Desliga todas as bombas que estiverem ligadas
*/
void desligarTodasAsBombas() {
  for (int indice = 0; indice < 3; indice++) {
    if (todasAsBombas[indice]->ligada) {
      desligarBomba(*todasAsBombas[indice]);
    }
  }
}

/*
  Aplica as condições C4, C5 e C6 para ligar e desligar as bombas
  Primeiro avaliam-se todas as paradas, depois as partidas (descarte, reposição, circulação)
*/
void controlarBombas() {
  // boias do bebedouro incoerentes: nada liga
  if (boiasDoBebedouroIncoerentes) {
    desligarTodasAsBombas();
    return;
  }

  bool bebedouroNoMinimo = snivel_beb_min.comSinal;
  bool bebedouroNoMaximo = snivel_beb_max.comSinal;
  bool aguaSujaCheia = snivel_agua_suja.comSinal;
  bool aguaLimpaNoMinimo = snivel_agua_limpa.comSinal;

  // paradas
  // C4: reposição para quando o bebedouro enche ou a água limpa acaba
  if (bomba1_reposicao.ligada && (bebedouroNoMaximo || aguaLimpaNoMinimo)) {
    desligarBomba(bomba1_reposicao);
  }
  // C5: circulação para quando o gato sai ou a água cai ao mínimo
  if (bomba3_circulacao.ligada && (ausenciaPorPeloMenos(TEMPO_DE_AUSENCIA_PARA_PARAR_CIRCULACAO_MS) || bebedouroNoMinimo)) {
    desligarBomba(bomba3_circulacao);
  }
  // C6: descarte para quando a água suja enche ou o bebedouro chega ao mínimo
  if (bomba2_descarte.ligada && (aguaSujaCheia || bebedouroNoMinimo)) {
    desligarBomba(bomba2_descarte);
  }

  // C6: mandar água suja do bebedouro para o reservatório de água suja
  bool estadoPermiteDescarte = (estadoDaTroca == ESTADO_AGUARDANDO) || (estadoDaTroca == ESTADO_DESCARTANDO);
  if (!bomba2_descarte.ligada
      && estadoPermiteDescarte
      && !bebedouroNoMinimo
      && !aguaSujaCheia
      && ausenciaPorPeloMenos(TEMPO_DE_AUSENCIA_PARA_DESCARTAR_MS)
      && !bomba1_reposicao.ligada
      && !bomba3_circulacao.ligada
      && bombaPodeLigar(bomba2_descarte)) {
    ligarBomba(bomba2_descarte);
    estadoDaTroca = ESTADO_DESCARTANDO;
  }

  // C4: mandar água limpa do reservatório para o bebedouro
  bool precisaRepor = ((estadoDaTroca == ESTADO_NORMAL) && bebedouroNoMinimo)
                      || ((estadoDaTroca == ESTADO_REABASTECENDO) && !bebedouroNoMaximo);
  if (!bomba1_reposicao.ligada
      && precisaRepor
      && !aguaLimpaNoMinimo
      && !bomba2_descarte.ligada
      && !bomba3_circulacao.ligada
      && bombaPodeLigar(bomba1_reposicao)) {
    ligarBomba(bomba1_reposicao);
  }

  // C5: circular a água enquanto o gato está presente
  if (!bomba3_circulacao.ligada
      && estadoDaTroca == ESTADO_NORMAL
      && !bebedouroNoMinimo
      && presencaPorPeloMenos(TEMPO_DE_PRESENCA_PARA_CIRCULAR_MS)
      && !bomba1_reposicao.ligada
      && !bomba2_descarte.ligada
      && bombaPodeLigar(bomba3_circulacao)) {
    ligarBomba(bomba3_circulacao);
  }

  // registra o último instante em que alguma bomba estava ligada
  if (algumaBombaEstaLigada()) {
    instanteDaUltimaBombaLigadaMs = millis();
  }
}

/*
  Proteção contra bomba ligada por tempo demais (protege os MOSFETs)
  Passou do tempo máximo contínuo: desliga a bomba e a deixa em pausa forçada
  Depois da pausa a lógica pode ligá-la de novo se as condições continuarem
*/
void protegerContraBombaLigadaPorTempoDemais() {
  for (int indice = 0; indice < 3; indice++) {
    Bomba& bomba = *todasAsBombas[indice];
    if (bomba.ligada && (millis() - bomba.instanteDeLigamentoMs > bomba.tempoMaximoLigadaMs)) {
      registrarEvento(
        String("PROTEÇÃO: ") + bomba.nome + " ligada por mais de " + String(bomba.tempoMaximoLigadaMs / 1000)
        + " s. Desligada, pausa forçada de " + String(PAUSA_FORCADA_DA_BOMBA_MS / 1000) + " s"
      );
      desligarBomba(bomba);
      if (bombaEmTesteManual == &bomba) bombaEmTesteManual = nullptr;
      bomba.emPausaForcada = true;
      bomba.fimDaPausaForcadaMs = millis() + PAUSA_FORCADA_DA_BOMBA_MS;
    }
  }
}

// ===============================================================
// qualidade da água e troca
// ===============================================================

/*
  Informa se a medição de qualidade é permitida agora
  Exige sensores submersos, bombas desligadas há um tempo, gato ausente e sem bloqueio pós-troca
*/
bool medicaoDeQualidadeEstaPermitida() {
  return !snivel_beb_min.comSinal
         && !bloqueioPosTrocaAtivo
         && !gatoPresente
         && bombasDesligadasPorPeloMenos(TEMPO_BOMBAS_DESLIGADAS_PARA_MEDIR_MS);
}

/*
  Explica em texto por que a medição não é permitida agora
*/
String motivoDaMedicaoNaoPermitida() {
  if (snivel_beb_min.comSinal) {
    return "bloqueada: bebedouro no mínimo (sensores fora da água)";
  }
  if (bloqueioPosTrocaAtivo) {
    return "bloqueada: bloqueio pós-troca (água estabilizando)";
  }
  if (gatoPresente) {
    return "bloqueada: gato presente";
  }
  if (algumaBombaEstaLigada()) {
    return "bloqueada: bomba ligada";
  }
  static String msgPausaBomba; 
  msgPausaBomba = "bloqueada: esperando bombas desligadas por " + String(TEMPO_BOMBAS_DESLIGADAS_PARA_MEDIR_MS / 1000) + " s"; 
  return msgPausaBomba.c_str();
}

/*
  Mede TDS e pH de forma alternada (um por intervalo) para um sensor não interferir no outro
  Sem medição permitida, mantém o último valor, exceto com o bebedouro no mínimo
  As medições continuam no estado morto (só leitura)
*/
void medirQualidadeDaAgua() {
  // Termina o bloqueio pós-troca quando o tempo de estabilização passa.
  if (bloqueioPosTrocaAtivo && (millis() - instanteDoFimDaTrocaMs >= TEMPO_DE_ESTABILIZACAO_APOS_TROCA_MS)) {
    bloqueioPosTrocaAtivo = false;
    registrarEvento("Fim do bloqueio pós-troca: medição liberada");
  }

  leituraDeQualidadePermitida = medicaoDeQualidadeEstaPermitida();

  // Valores simulados ficam disponíveis continuamente, mesmo quando a medição física estaria bloqueada.
  if (tdsSimulado) {
    tdsEmPpm = tdsSimuladoEmPpm;
    tdsValido = true;
  }
  if (phSimulado) {
    ph = phSimuladoValor;
    phValido = true;
  }

  // Sensores físicos fora da água deixam de fornecer leitura válida; os simulados permanecem válidos.
  if (snivel_beb_min.comSinal) {
    if (!tdsSimulado) tdsValido = false;
    if (!phSimulado) phValido = false;
    return;
  }

  if (!leituraDeQualidadePermitida || (tdsSimulado && phSimulado)) return;
  if (millis() - instanteDaUltimaMedicaoMs < INTERVALO_ENTRE_MEDICOES_DE_QUALIDADE_MS) return;

  // Alterna entre os sensores físicos disponíveis. Um sensor simulado não ocupa o turno de leitura.
  bool medirTdsAgora = proximaMedicaoEhTds;
  if (tdsSimulado && !phSimulado) medirTdsAgora = false;
  else if (phSimulado && !tdsSimulado) medirTdsAgora = true;

  if (medirTdsAgora && !tdsSimulado) {
    tdsEmPpm = calcularTdsPelaTensao(lerTensaoFiltradaEmVolts(PINO_SENSOR_TDS));
    tdsValido = true;
  } else if (!medirTdsAgora && !phSimulado) {
    ph = calcularPhPelaTensao(lerTensaoFiltradaEmVolts(PINO_SENSOR_PH));
    phValido = true;
  }
  proximaMedicaoEhTds = !medirTdsAgora;
  instanteDaUltimaMedicaoMs = millis();
}

/*
  Informa se o TDS indica água ruim (última medição válida)
*/
bool tdsEstaRuim() {
  return tdsValido && (tdsEmPpm > LIMITE_TDS_EM_PPM);
}

/*
  Informa se o pH está fora da faixa (última medição válida), independentemente de participar da decisão
*/
bool phEstaForaDaFaixa() {
  return phValido && ((ph < PH_MINIMO_ACEITAVEL) || (ph > PH_MAXIMO_ACEITAVEL));
}

/*
  Informa se a água é considerada ruim para a decisão de troca
  O TDS sempre conta; o pH só conta se phParticipaDaDecisao estiver ligado
*/
bool aguaTemQualidadeRuimParaTroca() {
  return tdsEstaRuim() || (phParticipaDaDecisao && phEstaForaDaFaixa());
}

/*
  Aplica as condições C3, C7 e C8, que mudam o estado da troca de água
*/
void atualizarEstadoDaTroca() {
  if (boiasDoBebedouroIncoerentes) {
    return;
  }

  bool bebedouroNoMinimo = snivel_beb_min.comSinal;
  bool bebedouroNoMaximo = snivel_beb_max.comSinal;

  // C3: registrar qualidade ruim (só no estado normal e com medição permitida)
  if (estadoDaTroca == ESTADO_NORMAL) {
    if (!aguaTemQualidadeRuimParaTroca()) {
      // qualidade voltou ao normal antes do tempo: a contagem zera
      if (qualidadeRuimEmAnalise) {
        registrarEvento("Qualidade voltou ao normal: contagem zerada");
      }
      qualidadeRuimEmAnalise = false;
    } else if (leituraDeQualidadePermitida) {
      if (!qualidadeRuimEmAnalise) {
        qualidadeRuimEmAnalise = true;
        instanteDoInicioDaQualidadeRuimMs = millis();
        registrarEvento("Qualidade ruim detectada: confirmando por " + String(TEMPO_DE_CONFIRMACAO_DE_QUALIDADE_RUIM_MS / 1000) + " s");
      } else if (millis() - instanteDoInicioDaQualidadeRuimMs >= TEMPO_DE_CONFIRMACAO_DE_QUALIDADE_RUIM_MS) {
        estadoDaTroca = ESTADO_AGUARDANDO;
        qualidadeRuimEmAnalise = false;
        registrarEvento("Qualidade ruim confirmada: estado AGUARDANDO");
      }
    }
  }

  // C7: descarte terminado (bebedouro no mínimo) passa para o reabastecimento
  if (((estadoDaTroca == ESTADO_DESCARTANDO) || (estadoDaTroca == ESTADO_AGUARDANDO)) && bebedouroNoMinimo) {
    estadoDaTroca = ESTADO_REABASTECENDO;
    registrarEvento("Descarte terminado: estado REABASTECENDO");
  }

  // C8: bebedouro cheio de novo, volta ao normal e bloqueia a medição por um tempo
  if ((estadoDaTroca == ESTADO_REABASTECENDO) && bebedouroNoMaximo) {
    estadoDaTroca = ESTADO_NORMAL;
    bloqueioPosTrocaAtivo = true;
    instanteDoFimDaTrocaMs = millis();
    tdsValido = false;
    phValido = false;
    qualidadeRuimEmAnalise = false;
    registrarEvento("Reabastecimento terminado: estado NORMAL (bloqueio de " + String(TEMPO_DE_ESTABILIZACAO_APOS_TROCA_MS / 1000) + " s)");
  }
}

// ===============================================================
// estado morto, comandos e resumo
// ===============================================================

/*
  Entra no ESTADO MORTO: desliga todas as bombas e para a lógica
*/
void entrarNoEstadoMorto() {
  modoManual = false;
  bombaEmTesteManual = nullptr;
  sistemaAtivo = false;
  desligarTodasAsBombas();
  for (int indice = 0; indice < 3; indice++) {
    digitalWrite(todasAsBombas[indice]->pinoDoMosfet, !NIVEL_LOGICO_BOMBA_LIGADA);
  }
  registrarEvento("=== ESTADO MORTO: bombas desligadas e lógica parada. Digite 1 para iniciar ===");
}

/*
  Entra no modo manual. A lógica automática fica totalmente suspensa.
*/
void entrarNoModoManual() {
  desligarTodasAsBombas();
  sistemaAtivo = false;
  modoManual = true;
  bombaEmTesteManual = nullptr;
  registrarEvento("=== MODO MANUAL: a= bomba1, s= bomba2, d= bomba3 (5 s); x= desligar tudo; 1= normal; 0= morto ===");
}

/*
  Aciona uma bomba somente no modo manual. Um teste dura 5 segundos.
  Se a mesma bomba já estiver ligada, a tecla desliga-a imediatamente.
  Se outra bomba estiver ligada, o novo comando é recusado.
*/
void acionarBombaManual(Bomba& bomba) {
  if (!modoManual) return;

  if (bomba.ligada) {
    desligarBomba(bomba);
    bombaEmTesteManual = nullptr;
    registrarEvento("Teste manual cancelado antes dos 5 s");
    return;
  }

  if (algumaBombaEstaLigada()) {
    registrarEvento("Comando ignorado: já existe outra bomba ligada. Aguarde terminar ou pressione x");
    return;
  }

  desligarTodasAsBombas();
  ligarBomba(bomba);
  if (bomba.ligada) {
    bombaEmTesteManual = &bomba;
    instanteInicioTesteManualMs = millis();
    registrarEvento("Teste manual: desligamento automático em 5 segundos");
  }
}

/*
  Encerra automaticamente cada acionamento manual após 5 segundos.
*/
void atualizarTesteManual() {
  if (!modoManual || bombaEmTesteManual == nullptr) return;

  if (millis() - instanteInicioTesteManualMs >= TEMPO_TESTE_MANUAL_MS) {
    desligarBomba(*bombaEmTesteManual);
    bombaEmTesteManual = nullptr;
    registrarEvento("Fim do teste manual de 5 segundos");
    instanteDaUltimaBombaLigadaMs = millis();
  }
}

/*
  Sai do estado morto e começa a lógica do zero (estado NORMAL)
*/
void iniciarSistema() {
  desligarTodasAsBombas();
  modoManual = false;
  bombaEmTesteManual = nullptr;
  estadoDaTroca = ESTADO_NORMAL;
  qualidadeRuimEmAnalise = false;
  bloqueioPosTrocaAtivo = false;
  instanteDaUltimaBombaLigadaMs = millis();
  for (int indice = 0; indice < 3; indice++) {
    todasAsBombas[indice]->emPausaForcada = false;
  }
  sistemaAtivo = true;
  registrarEvento("=== SISTEMA INICIADO: a lógica está valendo (estado NORMAL) ===");
}

/*
  Mostra a lista de comandos
*/
void imprimirAjuda() {
  Serial.println();
  Serial.println("=== Comandos ===");
  Serial.println("1 iniciar NORMAL | 0 ESTADO MORTO | 2 entrar no MODO MANUAL");
  Serial.println("No MODO MANUAL: a=bomba1, s=bomba2, d=bomba3 (5 s cada); x=desligar tudo");
  Serial.println("A tecla da bomba ativa também a desliga antes dos 5 s. Nunca liga duas juntas.");
  Serial.println("p pH na decisão | i inverter boias | m pausar terminal | ? ajuda");
  Serial.println("Simulação individual (Monitor Serial, terminar com Enter):");
  Serial.println("  @sim tds on|off       @valor tds 150");
  Serial.println("  @sim ph on|off        @valor ph 7.2");
  Serial.println("  @sim gato on|off      @valor gato 10   (distância em cm; <30 = presente)");
  Serial.println("  @sim bebMin|bebMax|aguaSuja|aguaLimpa on|off");
  Serial.println("  @valor bebMin|bebMax|aguaSuja|aguaLimpa 1|0 (1=fechada, 0=aberta)");
  Serial.println("Na página web, use o painel Sensores reais / simulados.");
  Serial.println("ATENÇÃO: em NORMAL, sensores simulados também podem acionar bombas reais.");
  Serial.println();
}

bool converterNumeroConfiguracao(const String& texto, float& resultado) {
  String limpo = texto;
  limpo.trim();
  if (limpo.length() == 0) return false;
  char* fim = nullptr;
  resultado = strtof(limpo.c_str(), &fim);
  return fim != limpo.c_str() && *fim == '\0' && !isnan(resultado) && !isinf(resultado);
}

// Configura uma fonte de sensor. Retorna false se o nome/valor não for válido.
bool configurarSensorSimulado(const String& sensorRecebido, bool simulado, const String& valor, bool atualizarValor) {
  String sensor = sensorRecebido;
  sensor.toLowerCase();
  sensor.trim();

  if (sensor == "tds") {
    if (atualizarValor) {
      float v;
      if (!converterNumeroConfiguracao(valor, v) || v < 0.0 || v > 5000.0) return false;
      tdsSimuladoEmPpm = v;
    }
    tdsSimulado = simulado;
    if (tdsSimulado) { tdsEmPpm = tdsSimuladoEmPpm; tdsValido = true; }
    else tdsValido = false;
  } else if (sensor == "ph") {
    if (atualizarValor) {
      float v;
      if (!converterNumeroConfiguracao(valor, v) || v < 0.0 || v > 14.0) return false;
      phSimuladoValor = v;
    }
    phSimulado = simulado;
    if (phSimulado) { ph = phSimuladoValor; phValido = true; }
    else phValido = false;
  } else if (sensor == "gato") {
    if (atualizarValor) {
      float v;
      if (!converterNumeroConfiguracao(valor, v) || v < 0.0 || v > 400.0) return false;
      distanciaSimuladaDoGatoEmCentimetros = v;
    }
    gatoSimulado = simulado;
    if (gatoSimulado) {
      distanciaDoGatoEmCentimetros = distanciaSimuladaDoGatoEmCentimetros;
      bool presente = distanciaDoGatoEmCentimetros < DISTANCIA_MAXIMA_DE_PRESENCA_EM_CENTIMETROS;
      if (presente != gatoPresente) {
        gatoPresente = presente;
        instanteDaUltimaMudancaDePresencaMs = millis();
        registrarEvento(String("Presença do gato simulada: ") + (gatoPresente ? "PRESENTE" : "AUSENTE"));
      }
    }
  } else {
    Boia* boia = nullptr;
    if (sensor == "bebmin") boia = &snivel_beb_min;
    else if (sensor == "bebmax") boia = &snivel_beb_max;
    else if (sensor == "agu suja" || sensor == "aguasuja") boia = &snivel_agua_suja;
    else if (sensor == "agualimpa") boia = &snivel_agua_limpa;
    if (boia == nullptr) return false;
    if (atualizarValor) {
      if (valor != "0" && valor != "1" && valor != "on" && valor != "off" && valor != "true" && valor != "false") return false;
      boia->valorSimulado = (valor == "1" || valor == "on" || valor == "true");
    }
    boia->simulada = simulado;
    if (boia->simulada) {
      boia->comSinal = boia->valorSimulado;
      boia->leituraBruta = boia->valorSimulado;
      boia->instanteDaMudancaMs = millis();
    }
  }

  qualidadeRuimEmAnalise = false;
  registrarEvento(String("Sensor ") + sensor + (simulado ? " configurado como SIMULADO" : " configurado como REAL"));
  return true;
}

void processarComandoTextoSerial(String linha) {
  linha.trim();
  linha.toLowerCase();
  if (!linha.startsWith("@")) return;
  int primeiroEspaco = linha.indexOf(' ');
  int segundoEspaco = (primeiroEspaco >= 0) ? linha.indexOf(' ', primeiroEspaco + 1) : -1;
  if (primeiroEspaco < 0 || segundoEspaco < 0) {
    Serial.println("Formato inválido. Use @sim SENSOR on|off ou @valor SENSOR VALOR");
    return;
  }
  String acao = linha.substring(1, primeiroEspaco);
  String sensor = linha.substring(primeiroEspaco + 1, segundoEspaco);
  String valor = linha.substring(segundoEspaco + 1);
  valor.trim();
  bool ok = false;
  if (acao == "sim") {
    if (valor == "on" || valor == "1" || valor == "true") ok = configurarSensorSimulado(sensor, true, "", false);
    else if (valor == "off" || valor == "0" || valor == "false") ok = configurarSensorSimulado(sensor, false, "", false);
  } else if (acao == "valor") {
    // Atualiza o valor mantendo a fonte atual; se ainda estiver real, apenas prepara o valor para quando simular.
    bool atual = false;
    if (sensor == "tds") atual = tdsSimulado;
    else if (sensor == "ph") atual = phSimulado;
    else if (sensor == "gato") atual = gatoSimulado;
    else if (sensor == "bebmin") atual = snivel_beb_min.simulada;
    else if (sensor == "bebmax") atual = snivel_beb_max.simulada;
    else if (sensor == "aguasuja") atual = snivel_agua_suja.simulada;
    else if (sensor == "agualimpa") atual = snivel_agua_limpa.simulada;
    ok = configurarSensorSimulado(sensor, atual, valor, true);
  }
  Serial.println(ok ? "Configuração de simulação aplicada." : "Comando/valor inválido. Confira o nome do sensor e a faixa permitida.");
}

/*
  Executa o comando de uma tecla recebida pelo Monitor Serial
  Argumentos:
    tecla: caractere digitado
*/
void tratarComando(char tecla) {
  switch (tecla) {
    case '1':
      iniciarSistema();
      break;
    case '0':
      entrarNoEstadoMorto();
      break;
    case '2':
      entrarNoModoManual();
      break;
    case 'a':
    case 'A':
      if (modoManual) acionarBombaManual(bomba1_reposicao);
      break;
    case 's':
    case 'S':
      if (modoManual) acionarBombaManual(bomba2_descarte);
      break;
    case 'd':
    case 'D':
      if (modoManual) acionarBombaManual(bomba3_circulacao);
      break;
    case 'x':
    case 'X':
      if (modoManual) {
        desligarTodasAsBombas();
        bombaEmTesteManual = nullptr;
        instanteDaUltimaBombaLigadaMs = millis();
        registrarEvento("MODO MANUAL: todas as bombas desligadas");
      }
      break;
    case 'm': 
    case 'M': 
      terminalPausado = !terminalPausado; 
      if (terminalPausado) { 
        Serial.println("\\n=== TERMINAL PAUSADO (digite 'm' para retomar) ==="); 
      } else { 
        Serial.println("\\n=== TERMINAL RETOMADO ==="); 
        instanteDoUltimoResumoMs = 0; // força imprimir um resumo assim que retomar 
      }
      break;
    case 'p':
    case 'P':
      phParticipaDaDecisao = !phParticipaDaDecisao;
      qualidadeRuimEmAnalise = false;
      registrarEvento(
        phParticipaDaDecisao ? "pH PARTICIPA da decisão de troca (TDS e pH decidem)"
                             : "pH IGNORADO na decisão de troca (só leitura, só o TDS decide)"
      );
      break;
    case 'i':
    case 'I':
      nivelLogicoComSinal = (nivelLogicoComSinal == HIGH) ? LOW : HIGH;
      configurarPinosDasBoias();
      registrarEvento(
        String("Lógica das boias: sinal em nível ") + (nivelLogicoComSinal == HIGH ? "ALTO (pull-down)" : "BAIXO (pull-up)")
      );
      break;
    case '?':
      imprimirAjuda();
      registrarEvento("Ajuda solicitada: 1=normal, 0=morto, 2=manual, a/s/d=testar bombas, x=desligar, p=pH, i=boias");
      instanteDoUltimoResumoMs = 0;
      break;
    default:
      // ignora Enter, espaço e outras teclas
      break;
  }
}

/*
  Lê os caracteres do Monitor Serial e executa os comandos
*/
void tratarComandosDoMonitorSerial() {
  while (Serial.available() > 0) {
    char c = (char)Serial.read();
    if (recebendoComandoTexto) {
      if (c == '\n' || c == '\r') {
        if (bufferComandoTexto.length() > 0) processarComandoTextoSerial(bufferComandoTexto);
        bufferComandoTexto = "";
        recebendoComandoTexto = false;
      } else if (bufferComandoTexto.length() < 100) {
        bufferComandoTexto += c;
      }
    } else if (c == '@') {
      recebendoComandoTexto = true;
      bufferComandoTexto = "@";
    } else {
      tratarComando(c);
    }
  }
}

/*
  Descreve o nível do bebedouro pelas duas boias
*/
const char* descreverNivelDoBebedouro() {
  if (snivel_beb_min.comSinal && snivel_beb_max.comSinal) {
    return "INCOERENTE (as duas fechadas: erro)";
  }
  if (snivel_beb_min.comSinal) {
    return "MÍNIMO";
  }
  if (snivel_beb_max.comSinal) {
    return "CHEIO";
  }
  return "intermediário";
}

/*
  Explica em texto o que o sistema espera que aconteça agora (ajuda a lembrar de mexer nas boias)
*/
String descreverProximoPasso() {
  if (modoManual) {
    if (bombaEmTesteManual != nullptr) return String("MANUAL: ") + bombaEmTesteManual->nome + " ligada; desliga automaticamente ao completar 5 s";
    return "MANUAL: escolha a= bomba1, s= bomba2 ou d= bomba3 (teste de 5 s)";
  }
  if (!sistemaAtivo) {
    return "ESTADO MORTO: nada aciona. Digite 1 para iniciar";
  }
  if (boiasDoBebedouroIncoerentes) {
    return "ERRO: as duas boias do bebedouro estão fechadas. Abra uma delas";
  }

  switch (estadoDaTroca) {
    case ESTADO_AGUARDANDO:
      if (snivel_beb_min.comSinal) {
        return "AGUARDANDO: bebedouro no mínimo, passa direto para REABASTECENDO";
      }
      if (snivel_agua_suja.comSinal) {
        return "AGUARDANDO: água suja cheia, o descarte não começa (ABRA snivel_agua_suja)";
      }
      if (gatoPresente) {
        return "AGUARDANDO: tire a mão do sensor de presença (descarte precisa de " + String(TEMPO_DE_AUSENCIA_PARA_DESCARTAR_MS / 1000) + " s de ausência)";
      }
      return "AGUARDANDO: o descarte deve começar em instantes";

    case ESTADO_DESCARTANDO:
      if (bomba2_descarte.ligada) {
        return "DESCARTANDO: bomba2 ligada. Para terminar, FECHE snivel_beb_min (água no mínimo)";
      }
      if (snivel_agua_suja.comSinal) {
        return "DESCARTANDO: pausado, água suja cheia. ABRA snivel_agua_suja para retomar";
      }
      if (bomba2_descarte.emPausaForcada) {
        return "DESCARTANDO: bomba2 em pausa forçada, volta sozinha";
      }
      return "DESCARTANDO: esperando gato ausente por " + String(TEMPO_DE_AUSENCIA_PARA_DESCARTAR_MS / 1000) + " s e outras bombas desligadas";

    case ESTADO_REABASTECENDO:
      if (bomba1_reposicao.ligada) {
        return "REABASTECENDO: bomba1 ligada. Para terminar, ABRA snivel_beb_min e depois FECHE snivel_beb_max";
      }
      if (snivel_agua_limpa.comSinal) {
        return "REABASTECENDO: parado, sem água limpa (ABRA snivel_agua_limpa)";
      }
      if (bomba1_reposicao.emPausaForcada) {
        return "REABASTECENDO: bomba1 em pausa forçada, volta sozinha";
      }
      return "REABASTECENDO: a bomba1 deve ligar em instantes";

    default:
      static String msgBloqueio, msgQualidade;
      if (bomba3_circulacao.emPausaForcada) { 
        return "NORMAL: bomba3 (circulação) em pausa forçada, aguardando liberação"; 
      }
      if (bloqueioPosTrocaAtivo) { 
        msgBloqueio = "NORMAL: bloqueio pós-troca, sem medir até acabar (" + String(TEMPO_DE_ESTABILIZACAO_APOS_TROCA_MS / 1000) + " s)"; 
        return msgBloqueio.c_str(); } 
      if (qualidadeRuimEmAnalise) { 
        msgQualidade = "NORMAL: qualidade ruim em análise (precisa se manter por " + String(TEMPO_DE_CONFIRMACAO_DE_QUALIDADE_RUIM_MS / 1000) + " s)"; 
        return msgQualidade.c_str(); 
    }
      return "NORMAL: nada pendente";
  }
}

/*
  Imprime no Monitor Serial um resumo do sistema a cada intervalo
*/
void imprimirResumo() {
  if (terminalPausado) return; // desativa o resumo periódico se o terminal estiver pausado

  if (millis() - instanteDoUltimoResumoMs < INTERVALO_DO_RESUMO_MS) {
    return;
  }
  instanteDoUltimoResumoMs = millis();

  Serial.println("--------------------------------------------------");
  Serial.print("[");
  Serial.print(millis() / 1000.0, 1);
  Serial.print(" s] MODO: ");
  Serial.print(modoManual ? "MODO MANUAL" : (sistemaAtivo ? "NORMAL/ATIVO" : "ESTADO MORTO"));
  Serial.print(" | troca: ");
  Serial.print(nomeDoEstado(estadoDaTroca));
  Serial.print(" | bombas 1 2 3 = ");
  Serial.print(bomba1_reposicao.ligada);
  Serial.print(bomba2_descarte.ligada);
  Serial.println(bomba3_circulacao.ligada);

  Serial.print("  bebedouro: ");
  Serial.print(descreverNivelDoBebedouro());
  Serial.print(" (min=");
  Serial.print(snivel_beb_min.comSinal);
  Serial.print(snivel_beb_min.simulada ? " SIM" : " REAL");
  Serial.print(" max=");
  Serial.print(snivel_beb_max.comSinal);
  Serial.print(snivel_beb_max.simulada ? " SIM" : " REAL");
  Serial.print(") | água suja cheia=");
  Serial.print(snivel_agua_suja.comSinal);
  Serial.print(snivel_agua_suja.simulada ? " SIM" : " REAL");
  Serial.print(" | água limpa no mínimo=");
  Serial.print(snivel_agua_limpa.comSinal);
  Serial.println(snivel_agua_limpa.simulada ? " SIM" : " REAL");

  Serial.print("  gato: ");
  Serial.print(gatoPresente ? "PRESENTE" : "ausente");
  Serial.print(gatoSimulado ? " [SIMULADO] (" : " [REAL] (");
  Serial.print(distanciaDoGatoEmCentimetros, 1);
  Serial.println(" cm)");

  Serial.print("  TDS: ");
  Serial.print(tdsValido ? String(tdsEmPpm, 0) + " ppm" : String("sem leitura"));
  Serial.print(tdsSimulado ? " [SIMULADO]" : " [REAL]");
  Serial.print(tdsEstaRuim() ? " (RUIM, decide)" : "");
  Serial.print(" | pH: ");
  Serial.print(phValido ? String(ph, 2) : String("sem leitura"));
  Serial.print(phSimulado ? " [SIMULADO]" : " [REAL]");
  Serial.print(phParticipaDaDecisao ? " (participa da decisão)" : " (só leitura)");
  Serial.println(phEstaForaDaFaixa() ? " FORA DA FAIXA" : "");

  Serial.print("  medição: ");
  Serial.println(leituraDeQualidadePermitida ? "permitida" : motivoDaMedicaoNaoPermitida());

  Serial.print("  próximo passo: ");
  Serial.println(descreverProximoPasso());
}

// ===============================================================
// interface web (servidor e API JSON)
// ===============================================================
void iniciarServidorWeb();
void tratarPaginaInicial();
void tratarApiStatus();
void tratarApiComando();
void tratarApiSimulacao();
String escaparJson(const String& valor);

// ===============================================================
// programa principal
// ===============================================================

/*
  Configura os pinos (bombas desligadas) e liga no estado morto
*/
void setup() {
  Serial.begin(115200);
  delay(500);
  iniciarServidorWeb();

  // bombas começam desligadas antes de virarem saída
  for (int indice = 0; indice < 3; indice++) {
    digitalWrite(todasAsBombas[indice]->pinoDoMosfet, !NIVEL_LOGICO_BOMBA_LIGADA);
    pinMode(todasAsBombas[indice]->pinoDoMosfet, OUTPUT);
  }

  // boias
  configurarPinosDasBoias();

  // ultrassônico
  pinMode(PINO_ULTRASSONICO_GATILHO, OUTPUT);
  pinMode(PINO_ULTRASSONICO_ECO, INPUT);

  // ADC de 12 bits com atenuação para ler até cerca de 3,1 V
  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);

  Serial.println();
  Serial.println("==================================================");
  Serial.println(" BEBEDOURO: WIFI + PAGINA WEB. LIGA NO ESTADO MORTO");
  Serial.println("==================================================");
  Serial.print("Motivo do último reinício: ");
  Serial.println(descreverMotivoDoReinicio(esp_reset_reason()));

  // leitura bruta das boias com tudo aberto (se vier 1 com as boias abertas, usar o comando i)
  delay(50);
  Serial.print("Leitura bruta das boias (abertas devem dar 0): ");
  for (int indice = 0; indice < 4; indice++) {
    Serial.print(todasAsBoias[indice]->nome);
    Serial.print("=");
    Serial.print(digitalRead(todasAsBoias[indice]->pino));
    Serial.print(" ");
  }
  Serial.println();

  imprimirAjuda();
  registrarEvento("=== ESTADO MORTO: nada vai ligar. Confira os sensores e digite 1 para iniciar ===");
}

/*
  Lê os sensores sempre; a lógica e as bombas só funcionam fora do estado morto
*/
void loop() {
  servidorWeb.handleClient();
  tratarComandosDoMonitorSerial();

  // leituras (sempre, inclusive no estado morto)
  lerNiveis();
  atualizarPresencaDoGato();
  medirQualidadeDaAgua();

  if (modoManual) {
    // No modo manual, nenhuma lógica automática ou condição dos sensores controla as bombas.
    atualizarTesteManual();
    protegerContraBombaLigadaPorTempoDemais();
  } else if (sistemaAtivo) {
    // lógica automática do modo NORMAL
    atualizarEstadoDaTroca();
    controlarBombas();
    protegerContraBombaLigadaPorTempoDemais();
  } else {
    // estado morto: garante as bombas desligadas
    desligarTodasAsBombas();
  }

  imprimirResumo();
}

// ===============================================================
// implementação da interface web
// ===============================================================

String escaparJson(const String& valor) {
  String saida;
  saida.reserve(valor.length() + 8);
  for (unsigned int i = 0; i < valor.length(); i++) {
    char c = valor[i];
    if (c == '"' || c == '\\') { saida += '\\'; saida += c; }
    else if (c == '\n') saida += "\\n";
    else if (c == '\r') saida += "\\r";
    else if (c == '\t') saida += "\\t";
    else if ((uint8_t)c >= 0x20) saida += c;
  }
  return saida;
}

void tratarPaginaInicial() {
  servidorWeb.send_P(200, "text/html; charset=utf-8", PAGINA_BEBEDOURO_HTML);
}

void tratarApiStatus() {
  String json;
  json.reserve(2600);
  const char* modo = modoManual ? "MANUAL" : (sistemaAtivo ? "NORMAL" : "MORTO");
  json += "{\"modo\":\""; json += modo; json += "\",\"estadoTroca\":\"";
  json += nomeDoEstado(estadoDaTroca); json += "\",\"uptimeSegundos\":"; json += String(millis() / 1000);
  json += ",\"bombas\":[";
  for (int i = 0; i < 3; i++) { if (i) json += ","; json += (todasAsBombas[i]->ligada ? "true" : "false"); }
  json += "],\"boias\":{";
  json += "\"bebMin\":"; json += (snivel_beb_min.comSinal ? "true" : "false");
  json += ",\"bebMax\":"; json += (snivel_beb_max.comSinal ? "true" : "false");
  json += ",\"aguaSujaCheia\":"; json += (snivel_agua_suja.comSinal ? "true" : "false");
  json += ",\"aguaLimpaMinimo\":"; json += (snivel_agua_limpa.comSinal ? "true" : "false");
  json += ",\"bebedouro\":\""; json += escaparJson(descreverNivelDoBebedouro()); json += "\"},";
  json += "\"gatoPresente\":"; json += (gatoPresente ? "true" : "false");
  json += ",\"distanciaCm\":"; json += String(distanciaDoGatoEmCentimetros, 1);
  json += ",\"tdsValido\":"; json += (tdsValido ? "true" : "false");
  json += ",\"tdsPpm\":"; json += String(tdsEmPpm, 1);
  json += ",\"tdsRuim\":"; json += (tdsEstaRuim() ? "true" : "false");
  json += ",\"phValido\":"; json += (phValido ? "true" : "false");
  json += ",\"ph\":"; json += String(ph, 2);
  json += ",\"phParticipa\":"; json += (phParticipaDaDecisao ? "true" : "false");
  json += ",\"phForaFaixa\":"; json += (phEstaForaDaFaixa() ? "true" : "false");
  json += ",\"medicaoPermitida\":"; json += (leituraDeQualidadePermitida ? "true" : "false");
  json += ",\"motivoMedicao\":\""; json += escaparJson(leituraDeQualidadePermitida ? "Medição permitida" : motivoDaMedicaoNaoPermitida()); json += "\"";
  json += ",\"proximoPasso\":\""; json += escaparJson(descreverProximoPasso()); json += "\"";
  json += ",\"bombaEmTeste\":\""; json += (bombaEmTesteManual ? escaparJson(bombaEmTesteManual->nome) : String("")); json += "\"";
  json += ",\"segundosTesteRestantes\":";
  if (bombaEmTesteManual) {
    unsigned long decorrido = millis() - instanteInicioTesteManualMs;
    unsigned long restante = (decorrido >= TEMPO_TESTE_MANUAL_MS) ? 0 : (TEMPO_TESTE_MANUAL_MS - decorrido + 999) / 1000;
    json += String(restante);
  } else json += "0";
  json += ",\"simulacao\":{\"tds\":{\"on\":"; json += (tdsSimulado ? "true" : "false"); json += ",\"valor\":"; json += String(tdsSimuladoEmPpm, 1); json += "},";
  json += "\"ph\":{\"on\":"; json += (phSimulado ? "true" : "false"); json += ",\"valor\":"; json += String(phSimuladoValor, 2); json += "},";
  json += "\"gato\":{\"on\":"; json += (gatoSimulado ? "true" : "false"); json += ",\"valor\":"; json += String(distanciaSimuladaDoGatoEmCentimetros, 1); json += "},";
  json += "\"bebMin\":{\"on\":"; json += (snivel_beb_min.simulada ? "true" : "false"); json += ",\"valor\":"; json += (snivel_beb_min.valorSimulado ? "true" : "false"); json += "},";
  json += "\"bebMax\":{\"on\":"; json += (snivel_beb_max.simulada ? "true" : "false"); json += ",\"valor\":"; json += (snivel_beb_max.valorSimulado ? "true" : "false"); json += "},";
  json += "\"aguaSuja\":{\"on\":"; json += (snivel_agua_suja.simulada ? "true" : "false"); json += ",\"valor\":"; json += (snivel_agua_suja.valorSimulado ? "true" : "false"); json += "},";
  json += "\"aguaLimpa\":{\"on\":"; json += (snivel_agua_limpa.simulada ? "true" : "false"); json += ",\"valor\":"; json += (snivel_agua_limpa.valorSimulado ? "true" : "false"); json += "}},";
  json += "\"eventos\":[";
  for (int i = 0; i < quantidadeEventosWeb; i++) {
    int idx = (indiceEventoWeb - 1 - i + QUANTIDADE_EVENTOS_WEB) % QUANTIDADE_EVENTOS_WEB;
    if (i) json += ",";
    json += "\""; json += escaparJson(eventosWeb[idx]); json += "\"";
  }
  json += "]}";
  servidorWeb.send(200, "application/json; charset=utf-8", json);
}

void tratarApiComando() {
  if (!servidorWeb.hasArg("cmd")) {
    servidorWeb.send(400, "application/json", "{\"ok\":false,\"erro\":\"Comando ausente\"}");
    return;
  }
  String cmd = servidorWeb.arg("cmd");
  if (cmd.length() != 1) {
    servidorWeb.send(400, "application/json", "{\"ok\":false,\"erro\":\"Comando inválido\"}");
    return;
  }
  char tecla = cmd[0];
  const char* permitidos = "102asdxpPiI?";
  bool permitido = false;
  for (const char* p = permitidos; *p; ++p) if (*p == tecla) permitido = true;
  if (!permitido) {
    servidorWeb.send(400, "application/json", "{\"ok\":false,\"erro\":\"Comando não permitido\"}");
    return;
  }
  tratarComando(tecla);
  servidorWeb.send(200, "application/json", "{\"ok\":true}");
}

void tratarApiSimulacao() {
  if (!servidorWeb.hasArg("sensor") || !servidorWeb.hasArg("simulado")) {
    servidorWeb.send(400, "application/json", "{\"ok\":false,\"erro\":\"Informe sensor e simulado\"}");
    return;
  }
  String sensor = servidorWeb.arg("sensor");
  String modo = servidorWeb.arg("simulado");
  bool simulado;
  if (modo == "1" || modo == "true" || modo == "on") simulado = true;
  else if (modo == "0" || modo == "false" || modo == "off") simulado = false;
  else {
    servidorWeb.send(400, "application/json", "{\"ok\":false,\"erro\":\"Estado de simulação inválido\"}");
    return;
  }
  bool temValor = servidorWeb.hasArg("valor");
  String valor = temValor ? servidorWeb.arg("valor") : "";
  if (!configurarSensorSimulado(sensor, simulado, valor, temValor)) {
    servidorWeb.send(400, "application/json", "{\"ok\":false,\"erro\":\"Sensor ou valor inválido\"}");
    return;
  }
  servidorWeb.send(200, "application/json", "{\"ok\":true}");
}

void iniciarServidorWeb() {
  WiFi.mode(WIFI_AP);
  bool iniciou = WiFi.softAP("bebedouro-gatos", "bebedouro123");
  if (iniciou) {
    Serial.println("Wi-Fi do bebedouro iniciado.");
    Serial.print("Rede: bebedouro-gatos | IP da página: http://");
    Serial.println(WiFi.softAPIP());
  } else {
    Serial.println("ERRO: não foi possível iniciar o ponto de acesso Wi-Fi.");
  }
  servidorWeb.on("/", HTTP_GET, tratarPaginaInicial);
  servidorWeb.on("/api/status", HTTP_GET, tratarApiStatus);
  servidorWeb.on("/api/comando", HTTP_POST, tratarApiComando);
  servidorWeb.on("/api/simulacao", HTTP_POST, tratarApiSimulacao);
  servidorWeb.onNotFound([]() { servidorWeb.send(404, "text/plain", "Página não encontrada"); });
  servidorWeb.begin();
}