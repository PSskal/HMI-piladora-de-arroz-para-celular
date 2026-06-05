# Protocolo UART para Electron

Conexion: USB serial del ESP32.

Configuracion:

- Baud rate: `115200`
- Data bits: `8`
- Parity: `none`
- Stop bits: `1`
- Line ending al enviar: `\n`

Cada comando se envia como texto ASCII terminado en salto de linea.

Ejemplos:

```text
START\n
STOP\n
EMERGENCY\n
HOME\n
GAP 0.50\n
GAP=-0.20\n
RODILLOS 15.3\n
PULIDOR 8.5\n
TOLVA 70\n
STATUS\n
```

Comandos aceptados:

| Comando | Descripcion |
| --- | --- |
| `START` | Inicia el arranque secuencial. |
| `STOP` | Detiene el proceso normal. |
| `EMERGENCY` | Ejecuta parada de emergencia. |
| `HOME` | Regresa la separacion de rodillos a `0.00 mm`. |
| `GAP <mm>` | Mueve la separacion de rodillos de forma relativa. Acepta positivos y negativos. |
| `GAP=<mm>` | Igual que `GAP <mm>`. |
| `RODILLOS <m/s>` | Ajusta la velocidad de rodillos entre `0` y `17 m/s`. |
| `RODILLOS=<m/s>` | Igual que `RODILLOS <m/s>`. |
| `PULIDOR <m/s>` | Ajusta la velocidad del pulidor entre `0` y `17 m/s`. |
| `PULIDOR=<m/s>` | Igual que `PULIDOR <m/s>`. |
| `TOLVA <pct>` | Ajusta la tolva entre `0` y `100 %`. |
| `TOLVA=<pct>` | Igual que `TOLVA <pct>`. |
| `STATUS` | Devuelve el estado actual como JSON en una linea. |

Respuestas del ESP32:

```text
@READY PILADORA_PRO_X UART 115200
@HELP START|STOP|EMERGENCY|HOME|GAP <mm>|RODILLOS <m/s>|PULIDOR <m/s>|TOLVA <0-100>|STATUS
@OK START
@OK STOP
@OK GAP 0.50
@OK RODILLOS 15.3
@OK PULIDOR 8.5
@OK TOLVA 70
@ERR UNKNOWN_COMMAND ABC
@ERR LINE_TOO_LONG
@EVENT EMERGENCY
@STATUS {"gap_mm":0.80,"rodillos":{"on":true,"ms":15.3},"pulidor":{"on":true,"ms":8.5},"tolva":{"on":true,"pct":70},"extractor":{"on":true}}
```

Notas de escalado:

- `RODILLOS` y `PULIDOR` reciben velocidad en metros por segundo.
- El ESP32 convierte `m/s` a Hz con: `targetHz = (m_s * VFD_MAX_HZ) / MAX_SPEED_MS`.
- Luego convierte Hz a escala Modbus con: `modbusValue = targetHz * 166.66`.
- Con `VFD_MAX_HZ = 60.0`, el valor `10000` equivale a `60 Hz` en el VFD.

En Electron, lee por lineas. Si una linea empieza con `@STATUS `, quita ese prefijo y pasa el resto a `JSON.parse`.

Ejemplo de envio desde Electron con `serialport`:

```js
port.write('STATUS\n')
port.write('TOLVA 70\n')
port.write('GAP -0.20\n')
port.write('RODILLOS 15.3\n')
port.write('PULIDOR 8.5\n')
```
