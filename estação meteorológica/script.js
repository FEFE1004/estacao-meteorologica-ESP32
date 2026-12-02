
let ultimosLogs = [];
let ref = null;
let contadorAnterior = -1;
let aoVivo = [];

const $ = id => document.getElementById(id);

const fmt = (v, c) =>
    v == null ? "--" : Number(v).toFixed(c);

function horaDe(l) {
    if (l.epoch > 0) return l.epoch;

    if (ref && l.tempoMs <= ref.ms) {
        return ref.epoch - (ref.ms - l.tempoMs) / 1000;
    }

    return null;
}

function fmtHora(s) {
    return s == null
        ? "--"
        : new Date(s * 1000).toLocaleString("pt-BR");
}

function rotulo(l) {
    const h = horaDe(l);

    if (h == null) {
        return (Number(l.tempoMs) / 1000).toFixed(0) + "s";
    }

    return new Date(h * 1000).toLocaleTimeString("pt-BR", {
        hour: "2-digit",
        minute: "2-digit"
    });
}

function faixa(logs, chave) {
    const v = logs
        .map(l => l[chave])
        .filter(x => x !== null && x !== undefined)
        .map(Number);

    if (v.length === 0) return null;

    let mn = Math.min.apply(null, v);
    let mx = Math.max.apply(null, v);

    if (mn === mx) {
        mn -= 1;
        mx += 1;
    }

    const folga = (mx - mn) * 0.1;

    return [mn - folga, mx + folga];
}

function desenharGrafico(logs) {
    const canvas = $("graficoSensores");
    const w = canvas.clientWidth;
    const h = 260;

    if (w === 0) return;

    const dpr = window.devicePixelRatio || 1;

    canvas.width = w * dpr;
    canvas.height = h * dpr;

    const ctx = canvas.getContext("2d");

    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    ctx.clearRect(0, 0, w, h);
    ctx.font = "12px Arial";

    const cor = getComputedStyle(document.body).color;

    if (logs.length < 2) {
        ctx.fillStyle = cor;
        ctx.textAlign = "center";
        ctx.fillText(
            "Aguardando registros (1 por minuto)...",
            w / 2,
            h / 2
        );
        return;
    }

    const m = {
        e: 50,
        d: 50,
        t: 30,
        b: 28
    };

    const iw = w - m.e - m.d;
    const ih = h - m.t - m.b;

    const ft = faixa(logs, "temperaturaC");
    const fu = faixa(logs, "umidade");

    for (let i = 0; i <= 4; i++) {
        const y = m.t + ih * i / 4;

        ctx.strokeStyle = "rgba(128,128,128,0.25)";
        ctx.lineWidth = 1;

        ctx.beginPath();
        ctx.moveTo(m.e, y);
        ctx.lineTo(w - m.d, y);
        ctx.stroke();

        if (ft) {
            ctx.fillStyle = "#ef5350";
            ctx.textAlign = "right";

            ctx.fillText(
                (ft[1] - (ft[1] - ft[0]) * i / 4).toFixed(1),
                m.e - 6,
                y + 4
            );
        }

        if (fu) {
            ctx.fillStyle = "#42a5f5";
            ctx.textAlign = "left";

            ctx.fillText(
                (fu[1] - (fu[1] - fu[0]) * i / 4).toFixed(1),
                w - m.d + 6,
                y + 4
            );
        }
    }

    function linha(chave, f, corLinha) {
        if (!f) return;

        ctx.beginPath();
        ctx.strokeStyle = corLinha;
        ctx.lineWidth = 2;

        let inicio = true;

        logs.forEach((l, i) => {
            if (l[chave] === null || l[chave] === undefined) {
                inicio = true;
                return;
            }

            const x = m.e + iw * i / (logs.length - 1);

            const y = m.t + ih * (
                1 - (Number(l[chave]) - f[0]) / (f[1] - f[0])
            );

            if (inicio) {
                ctx.moveTo(x, y);
                inicio = false;
            } else {
                ctx.lineTo(x, y);
            }
        });

        ctx.stroke();
    }

    linha("temperaturaC", ft, "#ef5350");
    linha("umidade", fu, "#42a5f5");

    ctx.textAlign = "left";
    ctx.fillStyle = "#ef5350";
    ctx.fillText("● Temperatura (°C)", m.e, 16);

    ctx.fillStyle = "#42a5f5";
    ctx.fillText("● Umidade (%)", m.e + 150, 16);

    ctx.fillStyle = cor;
    ctx.textAlign = "left";
    ctx.fillText(rotulo(logs[0]), m.e, h - 8);

    ctx.textAlign = "right";
    ctx.fillText(rotulo(logs[logs.length - 1]), w - m.d, h - 8);
}

function linhaTabela(valores) {
    const tr = document.createElement("tr");

    valores.forEach(v => {
        const td = document.createElement("td");
        td.textContent = v;
        tr.appendChild(td);
    });

    return tr;
}

function classificar(luz) {
    if (luz <= 50) {
        document.body.className = "escuro";
        return "Escuro";
    }

    if (luz <= 1000) {
        document.body.className = "ambiente";
        return "Luz ambiente";
    }

    document.body.className = "intenso";
    return "Luz forte";
}

function desenharAoVivo() {
    const tabela = $("aoVivo");
    tabela.innerHTML = "";

    aoVivo.forEach(r => {
        tabela.appendChild(
            linhaTabela([
                fmtHora(r.t),
                fmt(r.temp, 2),
                fmt(r.umid, 2),
                fmt(r.pres, 2),
                r.luz
            ])
        );
    });
}

async function carregarDados() {
    try {
        const resposta = await fetch("/dados", {
            cache: "no-store"
        });

        if (!resposta.ok) {
            throw new Error("Falha na leitura");
        }

        const d = await resposta.json();
        const agora = Date.now() / 1000;

        ref = {
            epoch: agora,
            ms: Number(d.tempoMs)
        };

        $("temperatura").textContent = fmt(d.temperaturaC, 2);
        $("umidade").textContent = fmt(d.umidade, 2);
        $("pressao").textContent = fmt(d.pressao, 2);

        $("luminosidade").textContent =
            classificar(Number(d.luminosidade));

        $("status").textContent = "ESP32 conectado";

        aoVivo.unshift({
            t: agora,
            temp: d.temperaturaC,
            umid: d.umidade,
            pres: d.pressao,
            luz: d.luminosidade
        });

        if (aoVivo.length > 10) {
            aoVivo.pop();
        }

        desenharAoVivo();

        if (d.registros !== contadorAnterior) {
            contadorAnterior = d.registros;
            carregarLogs();
        }

    } catch (erro) {
        console.error("Erro em /dados:", erro);
        $("status").textContent =
            "Erro ao conectar com o ESP32";
    }
}

async function carregarLogs() {
    try {
        const resposta = await fetch(
            "/logs?t=" + Date.now(),
            { cache: "no-store" }
        );

        if (!resposta.ok) {
            throw new Error("Falha ao consultar Flash");
        }

        const logs = await resposta.json();

        ultimosLogs = logs;

        const tabela = $("historico");
        tabela.innerHTML = "";

        $("quantidade").textContent =
            "Registros armazenados na Flash: " + logs.length;

        if (logs.length > 0) {
            $("ultimoRegistro").textContent =
                "Último registro salvo em: " +
                fmtHora(horaDe(logs[logs.length - 1]));
        } else {
            $("ultimoRegistro").textContent =
                "Nenhum registro armazenado ainda.";
        }

        logs.slice(-20).reverse().forEach(l => {
            tabela.appendChild(
                linhaTabela([
                    fmtHora(horaDe(l)),
                    fmt(l.temperaturaC, 2),
                    fmt(l.umidade, 2),
                    fmt(l.pressao, 2),
                    l.luminosidade
                ])
            );
        });

        desenharGrafico(logs.slice(-120));

    } catch (erro) {
        console.error("Erro ao carregar histórico:", erro);

        $("quantidade").textContent =
            "Erro ao consultar os registros da memória Flash.";
    }
}

async function limparLogs() {
    if (!confirm("Deseja realmente apagar todos os registros?")) {
        return;
    }

    try {
        const resposta = await fetch("/limpar-logs", {
            method: "POST"
        });

        if (!resposta.ok) {
            throw new Error("Erro ao apagar");
        }

        await carregarLogs();
        alert("Histórico apagado!");

    } catch (erro) {
        alert("Não foi possível apagar o histórico.");
    }
}

function fmtTempo(ms) {
    const s = Math.floor(ms / 1000);
    const d = Math.floor(s / 86400);
    const h = Math.floor(s % 86400 / 3600);
    const m = Math.floor(s % 3600 / 60);

    return (d ? d + "d " : "") + h + "h " + m + "min";
}

function cartao(titulo, valor) {
    const c = document.createElement("div");
    const t = document.createElement("h3");
    const v = document.createElement("span");

    c.className = "card";
    v.className = "valor";

    t.textContent = titulo;
    v.textContent = valor;

    c.append(t, v);

    return c;
}

async function carregarStatus() {
    try {
        const resposta = await fetch("/status", {
            cache: "no-store"
        });

        if (!resposta.ok) {
            throw new Error("Falha no status");
        }

        const s = await resposta.json();

        const estado = {
            ok: "OK",
            instavel: "Instável",
            falha: "Falha",
            ausente: "Ausente"
        };

        const rssi = s.rede.rssi != null
            ? " (" + s.rede.rssi + " dBm)"
            : "";

        const flash = s.flash.montada
            ? Math.round(s.flash.usado / 1024) +
              " / " +
              Math.round(s.flash.total / 1024) +
              " KB"
            : "Indisponível";

        const caixa = $("statusSistema");
        caixa.innerHTML = "";

        [
            ["Tempo ligado", fmtTempo(s.uptimeMs)],
            ["Memória livre", Math.round(s.heapLivre / 1024) + " KB"],
            ["Flash usada", flash],
            ["Sensor HTU21D", estado[s.sensores.htu]],
            ["Sensor BMP180", estado[s.sensores.bmp]],
            ["Rede", s.rede.modo + rssi],
            ["Endereço IP", s.rede.ip],
            ["Quedas de Wi-Fi", s.rede.quedas],
            ["Relógio", s.hora.valida ? "Sincronizado" : "Sem hora real"]
        ].forEach(i => {
            caixa.appendChild(cartao(i[0], i[1]));
        });

    } catch (erro) {
        console.error("Erro em /status:", erro);
    }
}

async function iniciar() {
    try {
        await fetch(
            "/hora?t=" + Math.floor(Date.now() / 1000),
            { method: "POST" }
        );
    } catch (erro) {}

    carregarDados();
    carregarStatus();

    setInterval(carregarDados, 2000);
    setInterval(carregarStatus, 10000);
}

window.addEventListener("resize", () => {
    desenharGrafico(ultimosLogs.slice(-120));
});

iniciar();
