#ifndef PAGINA_BEBEDOURO_H
#define PAGINA_BEBEDOURO_H

#include <Arduino.h>

// Interface servida pelo ESP32 em http://192.168.4.1
// Os valores são atualizados pela API sem recarregar a página.
static const char PAGINA_BEBEDOURO_HTML[] PROGMEM = R"BEBEDOUROHTML(
<!DOCTYPE html>
<html lang="pt-BR">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="theme-color" content="#142b3b">
<title>Bebedouro dos gatos</title>
<style>
:root{color-scheme:dark;--bg:#101b25;--panel:#192a38;--line:#304657;--text:#edf4f8;--muted:#a9bbc8;--blue:#4ba3d3;--green:#2fa879;--red:#d65c5c;--amber:#d49a3a}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--text);font:15px/1.45 system-ui,-apple-system,Segoe UI,Roboto,sans-serif}
header{padding:20px max(16px,calc((100% - 1100px)/2));background:#142b3b;border-bottom:1px solid var(--line)}h1{font-size:23px;margin:0 0 4px}header p{margin:0;color:var(--muted)}main{max-width:1100px;margin:auto;padding:16px;display:grid;gap:14px}.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(220px,1fr));gap:12px}.panel{background:var(--panel);border:1px solid var(--line);border-radius:12px;padding:15px;min-width:0}.panel h2{font-size:16px;margin:0 0 12px}.big{font-size:25px;font-weight:700}.muted{color:var(--muted)}.status{display:inline-block;padding:5px 10px;border-radius:20px;background:#344b5c;font-weight:700}.ok{color:#7de0b4}.bad{color:#ff9a9a}.warn{color:#ffd17a}.line{display:flex;justify-content:space-between;gap:10px;padding:7px 0;border-bottom:1px solid #2a4050}.line:last-child{border:0}.pump{padding:10px;border:1px solid var(--line);border-radius:9px;margin:7px 0;display:flex;justify-content:space-between;gap:8px}.on{color:#7de0b4;font-weight:700}.off{color:var(--muted)}.actions{display:flex;flex-wrap:wrap;gap:8px}.actions button{border:0;border-radius:8px;padding:11px 14px;color:white;background:#31546a;font-weight:650;font-size:14px;cursor:pointer}.actions button.primary{background:#247eae}.actions button.danger{background:#9c3f45}.actions button.manual{background:#277c5e}.actions button:disabled{opacity:.35;cursor:not-allowed}.hint{font-size:13px;color:var(--muted);margin:10px 0 0}.events{max-height:260px;overflow:auto;font:13px/1.5 ui-monospace,SFMono-Regular,Consolas,monospace}.event{padding:6px 0;border-bottom:1px solid #2a4050;overflow-wrap:anywhere}.event:last-child{border:0}.footer{color:var(--muted);font-size:12px;text-align:center;padding:4px 0 16px}.two{display:grid;grid-template-columns:repeat(auto-fit,minmax(280px,1fr));gap:12px}.notice{padding:10px 12px;border-radius:8px;background:#263d4d;border-left:4px solid var(--blue)}.simrow{display:grid;grid-template-columns:minmax(145px,1.4fr) minmax(105px,.8fr) minmax(90px,1fr) auto auto;align-items:center;gap:8px;padding:9px 0;border-bottom:1px solid #2a4050}.simrow:last-of-type{border:0}.simrow label{font-weight:600}.simrow select,.simrow input{min-width:0;width:100%;border:1px solid var(--line);border-radius:7px;background:#10202c;color:var(--text);padding:9px;font:inherit}.simrow button{border:0;border-radius:7px;background:#31546a;color:white;padding:9px 12px;font-weight:650;cursor:pointer}.simrow span{color:var(--muted);font-size:13px}@media(max-width:600px){.simrow{grid-template-columns:1fr 1fr}.simrow label{grid-column:1/-1}.simrow button{width:100%}}
</style>
</head>
<body>
<header><h1>Bebedouro dos gatos</h1><p>Painel local do ESP32 · atualização automática a cada 3 segundos</p></header>
<main>
  <section class="grid">
    <div class="panel"><h2>Modo do sistema</h2><div id="modo" class="big">Conectando...</div><div class="muted" id="estado">Aguardando dados do ESP32</div></div>
    <div class="panel"><h2>Estado da troca</h2><div id="troca" class="big">—</div><div class="muted" id="uptime">Tempo ligado: —</div></div>
    <div class="panel"><h2>Próxima ação / orientação</h2><div id="proximo">—</div></div>
  </section>

  <section class="two">
    <div class="panel"><h2>Bombas</h2>
      <div class="pump"><span>Bomba 1 · reposição</span><strong id="bomba1" class="off">DESLIGADA</strong></div>
      <div class="pump"><span>Bomba 2 · descarte</span><strong id="bomba2" class="off">DESLIGADA</strong></div>
      <div class="pump"><span>Bomba 3 · circulação</span><strong id="bomba3" class="off">DESLIGADA</strong></div>
      <div class="notice" id="testeManual">Nenhum teste manual em andamento.</div>
    </div>
    <div class="panel"><h2>Sensores de nível</h2>
      <div class="line"><span>Nível do bebedouro</span><strong id="nivelBeb">—</strong></div>
      <div class="line"><span>Boia do mínimo</span><strong id="bebMin">—</strong></div>
      <div class="line"><span>Boia do máximo</span><strong id="bebMax">—</strong></div>
      <div class="line"><span>Água suja cheia</span><strong id="aguaSuja">—</strong></div>
      <div class="line"><span>Água limpa no mínimo</span><strong id="aguaLimpa">—</strong></div>
    </div>
  </section>

  <section class="grid">
    <div class="panel"><h2>Presença do gato</h2><div id="gato" class="big">—</div><div class="muted" id="distancia">Distância: —</div></div>
    <div class="panel"><h2>Qualidade · TDS</h2><div id="tds" class="big">—</div><div id="tdsEstado" class="muted">—</div></div>
    <div class="panel"><h2>Qualidade · pH</h2><div id="ph" class="big">—</div><div id="phEstado" class="muted">—</div></div>
    <div class="panel"><h2>Medição de qualidade</h2><div id="medicao" class="big">—</div><div id="motivoMedicao" class="muted">—</div></div>
  </section>

  <section class="panel"><h2>Controles do sistema</h2>
    <div class="actions">
      <button class="primary" onclick="enviar('1')">Iniciar modo normal</button>
      <button class="danger" onclick="confirmarMorto()">Estado morto · desligar tudo</button>
      <button class="manual" onclick="enviar('2')">Entrar no modo manual</button>
    </div>
    <p class="hint">Ao entrar no modo manual, todas as bombas são desligadas e a lógica automática deixa de comandá-las.</p>
  </section>

  <section class="panel"><h2>Testes manuais das bombas</h2>
    <div class="actions">
      <button class="manual" id="cmdA" onclick="enviar('a')">Testar bomba 1 · reposição · 5 s</button>
      <button class="manual" id="cmdS" onclick="enviar('s')">Testar bomba 2 · descarte · 5 s</button>
      <button class="manual" id="cmdD" onclick="enviar('d')">Testar bomba 3 · circulação · 5 s</button>
      <button class="danger" id="cmdX" onclick="enviar('x')">Desligar todas as bombas</button>
    </div>
    <p class="hint">Estes quatro comandos só ficam disponíveis no modo manual. Cada acionamento termina automaticamente após 5 segundos. A tecla do teste ativo também pode cancelar o teste antes do tempo.</p>
  </section>

  <section class="panel"><h2>Configurações e diagnóstico</h2>
    <div class="actions">
      <button id="cmdP" onclick="enviar('p')">Alternar participação do pH</button>
      <button id="cmdI" onclick="enviar('i')">Inverter lógica das boias</button>
      <button onclick="enviar('?')">Exibir ajuda / comandos</button>
    </div>
    <p class="hint" id="phConfiguracao">Participação do pH: —</p>
    <p class="hint">As configurações pH e lógica das boias permanecem acessíveis nos modos normal, morto e manual, como no Monitor Serial.</p>
  </section>

  <section class="panel"><h2>Sensores reais / simulados</h2>
    <p class="hint">Cada sensor pode ser configurado separadamente. Em modo REAL, o ESP32 usa o pino físico; em SIMULADO, usa o valor informado abaixo. As simulações começam desativadas após reiniciar o ESP32.</p>
    <div class="simrow"><label for="simTdsMode">TDS</label><select id="simTdsMode"><option value="0">REAL</option><option value="1">SIMULADO</option></select><input id="simTdsValue" type="number" min="0" max="5000" step="1" value="80" aria-label="TDS simulado em ppm"><span>ppm</span><button onclick="salvarSensor('tds')">Aplicar</button></div>
    <div class="simrow"><label for="simPhMode">pH</label><select id="simPhMode"><option value="0">REAL</option><option value="1">SIMULADO</option></select><input id="simPhValue" type="number" min="0" max="14" step="0.01" value="7.2" aria-label="pH simulado"><span>pH</span><button onclick="salvarSensor('ph')">Aplicar</button></div>
    <div class="simrow"><label for="simGatoMode">Presença do gato</label><select id="simGatoMode"><option value="0">REAL</option><option value="1">SIMULADO</option></select><input id="simGatoValue" type="number" min="0" max="400" step="1" value="400" aria-label="Distância simulada em centímetros"><span>cm</span><button onclick="salvarSensor('gato')">Aplicar</button></div>
    <div class="simrow"><label for="simBebMinMode">Boia bebedouro mínimo</label><select id="simBebMinMode"><option value="0">REAL</option><option value="1">SIMULADO</option></select><select id="simBebMinValue"><option value="0">ABERTA</option><option value="1">FECHADA</option></select><button onclick="salvarSensor('bebMin')">Aplicar</button></div>
    <div class="simrow"><label for="simBebMaxMode">Boia bebedouro máximo</label><select id="simBebMaxMode"><option value="0">REAL</option><option value="1">SIMULADO</option></select><select id="simBebMaxValue"><option value="0">ABERTA</option><option value="1">FECHADA</option></select><button onclick="salvarSensor('bebMax')">Aplicar</button></div>
    <div class="simrow"><label for="simAguaSujaMode">Boia água suja</label><select id="simAguaSujaMode"><option value="0">REAL</option><option value="1">SIMULADO</option></select><select id="simAguaSujaValue"><option value="0">ABERTA</option><option value="1">FECHADA</option></select><button onclick="salvarSensor('aguaSuja')">Aplicar</button></div>
    <div class="simrow"><label for="simAguaLimpaMode">Boia água limpa</label><select id="simAguaLimpaMode"><option value="0">REAL</option><option value="1">SIMULADO</option></select><select id="simAguaLimpaValue"><option value="0">ABERTA</option><option value="1">FECHADA</option></select><button onclick="salvarSensor('aguaLimpa')">Aplicar</button></div>
    <div class="notice warn" style="margin-top:12px">Atenção: em modo NORMAL, valores simulados também comandam a automação e podem ligar bombas reais. Faça os primeiros testes com as bombas desconectadas.</div>
    <p class="hint" id="statusSimulacao">Estado das simulações: aguardando dados...</p>
  </section>

  <section class="panel"><h2>Eventos recentes</h2><div id="eventos" class="events">Aguardando eventos...</div></section>
  <div class="footer">Conexão local direta com o ESP32 · sem internet</div>
</main>
<script>
const el=id=>document.getElementById(id);
function texto(id,valor){el(id).textContent=valor;}
function boolLabel(v){return v?'FECHADA / COM SINAL':'ABERTA / SEM SINAL';}
async function enviar(cmd){
  try{
    const r=await fetch('/api/comando',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'cmd='+encodeURIComponent(cmd)});
    const j=await r.json(); if(!r.ok||!j.ok) throw new Error(j.erro||'Comando recusado');
    await atualizar();
  }catch(e){alert('Não foi possível enviar o comando ao ESP32: '+e.message);}
}
function confirmarMorto(){if(confirm('Entrar no ESTADO MORTO? Todas as bombas serão desligadas e a lógica automática será parada.'))enviar('0');}
async function salvarSensor(sensor){
  const prefixos={tds:'simTds',ph:'simPh',gato:'simGato',bebMin:'simBebMin',bebMax:'simBebMax',aguaSuja:'simAguaSuja',aguaLimpa:'simAguaLimpa'};
  const prefixo=prefixos[sensor];
  const parametros=new URLSearchParams();
  parametros.set('sensor',sensor);
  parametros.set('simulado',el(prefixo+'Mode').value);
  parametros.set('valor',el(prefixo+'Value').value);
  try{
    const r=await fetch('/api/simulacao',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:parametros.toString()});
    const j=await r.json();if(!r.ok||!j.ok)throw new Error(j.erro||'Configuração recusada');
    await atualizar();
  }catch(e){alert('Não foi possível configurar a simulação: '+e.message);}
}
function atualizarControleSimulacao(sensor,dados,prefixo,booleano=false){
  const modo=el(prefixo+'Mode'),valor=el(prefixo+'Value');
  if(document.activeElement!==modo)modo.value=dados.on?'1':'0';
  if(document.activeElement!==valor)valor.value=booleano?(dados.valor?'1':'0'):dados.valor;
}
async function atualizar(){
  try{
    const r=await fetch('/api/status?_='+Date.now(),{cache:'no-store'});if(!r.ok)throw new Error('HTTP '+r.status);const d=await r.json();
    texto('modo',d.modo==='MANUAL'?'MODO MANUAL':d.modo==='NORMAL'?'NORMAL / ATIVO':'ESTADO MORTO');
    texto('estado',d.modo==='MANUAL'?'Comandos manuais habilitados':d.modo==='NORMAL'?'Controle automático habilitado':'Bombas bloqueadas; lógica parada');
    texto('troca',d.estadoTroca);texto('uptime','Tempo ligado: '+d.uptimeSegundos+' s');texto('proximo',d.proximoPasso);
    d.bombas.forEach((ligada,i)=>{const n=el('bomba'+(i+1));n.textContent=ligada?'LIGADA':'DESLIGADA';n.className=ligada?'on':'off';});
    texto('nivelBeb',d.boias.bebedouro);texto('bebMin',boolLabel(d.boias.bebMin));texto('bebMax',boolLabel(d.boias.bebMax));texto('aguaSuja',boolLabel(d.boias.aguaSujaCheia));texto('aguaLimpa',boolLabel(d.boias.aguaLimpaMinimo));
    texto('gato',d.gatoPresente?'PRESENTE':'AUSENTE');texto('distancia','Distância: '+Number(d.distanciaCm).toFixed(1)+' cm');
    texto('tds',d.tdsValido?Number(d.tdsPpm).toFixed(0)+' ppm':'Sem leitura');texto('tdsEstado',d.tdsValido?(d.tdsRuim?'Qualidade acima do limite configurado':'Dentro do limite configurado'):'Aguardando leitura válida');
    texto('ph',d.phValido?Number(d.ph).toFixed(2):'Sem leitura');texto('phEstado',d.phValido?(d.phForaFaixa?'FORA DA FAIXA':'Dentro da faixa'):'Aguardando leitura válida');
    texto('medicao',d.medicaoPermitida?'PERMITIDA':'BLOQUEADA');texto('motivoMedicao',d.motivoMedicao);
    texto('phConfiguracao','Participação do pH na decisão: '+(d.phParticipa?'ATIVADA':'DESATIVADA'));
    atualizarControleSimulacao('tds',d.simulacao.tds,'simTds');
    atualizarControleSimulacao('ph',d.simulacao.ph,'simPh');
    atualizarControleSimulacao('gato',d.simulacao.gato,'simGato');
    atualizarControleSimulacao('bebMin',d.simulacao.bebMin,'simBebMin',true);
    atualizarControleSimulacao('bebMax',d.simulacao.bebMax,'simBebMax',true);
    atualizarControleSimulacao('aguaSuja',d.simulacao.aguaSuja,'simAguaSuja',true);
    atualizarControleSimulacao('aguaLimpa',d.simulacao.aguaLimpa,'simAguaLimpa',true);
    const ativos=Object.keys(d.simulacao).filter(k=>d.simulacao[k].on);
    texto('statusSimulacao',ativos.length?'Sensores simulados: '+ativos.join(', '):'Todos os sensores usando leitura REAL.');
    texto('tdsEstado',d.tdsValido?(d.tdsRuim?'Qualidade acima do limite configurado':'Dentro do limite configurado')+(d.simulacao.tds.on?' · SIMULADO':' · REAL'):'Aguardando leitura válida'+(d.simulacao.tds.on?' · SIMULADO':' · REAL'));
    texto('phEstado',(d.phValido?(d.phForaFaixa?'FORA DA FAIXA':'Dentro da faixa'):'Aguardando leitura válida')+(d.simulacao.ph.on?' · SIMULADO':' · REAL'));
    texto('distancia','Distância: '+Number(d.distanciaCm).toFixed(1)+' cm · '+(d.simulacao.gato.on?'SIMULADO':'REAL'));
    texto('bebMin',boolLabel(d.boias.bebMin)+(d.simulacao.bebMin.on?' · SIMULADA':' · REAL'));
    texto('bebMax',boolLabel(d.boias.bebMax)+(d.simulacao.bebMax.on?' · SIMULADA':' · REAL'));
    texto('aguaSuja',boolLabel(d.boias.aguaSujaCheia)+(d.simulacao.aguaSuja.on?' · SIMULADA':' · REAL'));
    texto('aguaLimpa',boolLabel(d.boias.aguaLimpaMinimo)+(d.simulacao.aguaLimpa.on?' · SIMULADA':' · REAL'));
    texto('gato',(d.gatoPresente?'PRESENTE':'AUSENTE')+(d.simulacao.gato.on?' · SIMULADO':' · REAL'));
    texto('testeManual',d.bombaEmTeste?('Teste ativo: '+d.bombaEmTeste+' · desliga em aproximadamente '+d.segundosTesteRestantes+' s'):'Nenhum teste manual em andamento.');
    const manual=d.modo==='MANUAL';['cmdA','cmdS','cmdD','cmdX'].forEach(id=>el(id).disabled=!manual);
    texto('eventos', '');
    const box=el('eventos');box.innerHTML='';
    if(d.eventos.length===0){box.textContent='Nenhum evento registrado desde a inicialização.';}else d.eventos.forEach(ev=>{const div=document.createElement('div');div.className='event';div.textContent=ev;box.appendChild(div);});
  }catch(e){texto('modo','SEM CONEXÃO');texto('estado','Tentando reconectar ao ESP32...');}
}
atualizar();setInterval(atualizar,3000);
</script>
</body>
</html>
)BEBEDOUROHTML";

#endif
