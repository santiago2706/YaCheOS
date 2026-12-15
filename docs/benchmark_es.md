# Benchmark de rendimiento con E/S: efecto del quantum en Round Robin (S4.4)

**Responsable:** Integrante 4 · **Motor medido:** planificador C con ráfagas de E/S (S4.1, Integrante 2)
**Código:** [`tests_python/io_benchmark.py`](../tests_python/io_benchmark.py) · **Pruebas:** [`tests_python/test_io_benchmark.py`](../tests_python/test_io_benchmark.py) · **Datos:** [`docs/benchmarks/`](benchmarks/)

## 1. Pregunta

¿Cómo varían el *throughput* y el tiempo de respuesta de Round Robin según el quantum cuando los procesos alternan ráfagas frecuentes de CPU y de E/S?

## 2. Método

1. Se generan tres cargas deterministas de 10 procesos (semilla `2026`, llegadas entre 0 y 20). Cada proceso alterna `CPU, E/S, CPU, …` y termina en CPU.

   | Perfil | Ráfagas de CPU por proceso | CPU (ticks) | E/S (ticks) | CPU total | E/S total |
   |---|---|---|---|---:|---:|
   | `io_intensivo` | 4–6 | 1–4 | 10–25 | 122 | 696 |
   | `mixto` | 3–4 | 2–8 | 4–10 | 178 | 183 |
   | `cpu_intensivo` | 1–2 | 8–16 | 1–3 | 159 | 10 |

2. Para cada perfil y cada quantum `q ∈ {1, 2, 3, 4, 5, 6, 8, 10, 12, 16}` se ejecuta el binario C real (`scheduler --algo RR`).
3. **Auditoría previa:** cada una de las 30 corridas se compara tick a tick con un oráculo Python independiente (`rr_with_io`): traza de CPU, eventos `IO_BLOCK`/`IO_INTERRUPT`, métricas por proceso, utilización y throughput. Si hubiera una diferencia, el benchmark se detiene sin publicar datos. Las 30 corridas coinciden.
4. Métricas: `throughput = n / tiempo_total`; respuesta = primer despacho − llegada; retorno = fin − llegada; espera = retorno − CPU − E/S (tiempo en READY); despachos = segmentos de CPU de la traza.
5. El motor no modela el costo de cambio de contexto. Para discutirlo se añade una **estimación analítica** con `c = 0.5` ticks por despacho: `throughput_c = n / (tiempo_total + c · despachos)` (líneas punteadas).

Modelo del simulador: ticks enteros, dispositivos de E/S sin contención (cada proceso bloqueado avanza en paralelo), las interrupciones de fin de E/S y las llegadas se encolan antes de reinsertar al proceso desalojado, empates por PID.

Reproducir:

```powershell
python tests_python/io_benchmark.py            # regenera docs/benchmarks/
python -m pytest -q tests_python/test_io_benchmark.py
```

## 3. Resultados

![Throughput vs quantum](benchmarks/throughput_vs_quantum.svg)

![Respuesta vs quantum](benchmarks/respuesta_vs_quantum.svg)

![Retorno vs quantum](benchmarks/retorno_vs_quantum.svg)

![Despachos vs quantum](benchmarks/despachos_vs_quantum.svg)

Resumen (tabla completa en [`benchmarks/io_benchmark_tabla.md`](benchmarks/io_benchmark_tabla.md)):

| Perfil | q | Tiempo total | Throughput | Throughput con c=0.5 | Respuesta | Retorno | CPU % | Despachos |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| io_intensivo | 1 | 148 | 0.0676 | 0.0490 | 1.80 | 104.50 | 82.43 | 112 |
| io_intensivo | 4 | 146 | 0.0685 | 0.0583 | 4.50 | 108.90 | 83.56 | 51 |
| io_intensivo | 16 | 146 | 0.0685 | 0.0583 | 4.50 | 108.90 | 83.56 | 51 |
| mixto | 1 | 182 | 0.0549 | 0.0375 | 2.90 | 140.40 | 97.80 | 170 |
| mixto | 4 | 182 | 0.0549 | 0.0475 | 11.60 | 138.30 | 97.80 | 57 |
| mixto | 16 | 182 | 0.0549 | 0.0500 | 16.60 | 145.90 | 97.80 | 36 |
| cpu_intensivo | 1 | 159 | 0.0629 | 0.0421 | 3.60 | 114.70 | 100.00 | 157 |
| cpu_intensivo | 4 | 159 | 0.0629 | 0.0551 | 15.80 | 112.50 | 100.00 | 45 |
| cpu_intensivo | 16 | 159 | 0.0629 | 0.0602 | 42.80 | 87.60 | 100.00 | 14 |

## 4. Análisis

1. **El tiempo de respuesta crece con el quantum.** En `cpu_intensivo` pasa de 3.6 a 42.8 ticks (×12) entre `q = 1` y `q = 16`; en `mixto`, de 2.9 a 16.6. Con quantum pequeño cada proceso obtiene la CPU pronto, que es el objetivo de RR en sistemas interactivos.
2. **Sin costo de cambio, el throughput casi no depende del quantum.** RR es conservativo en trabajo: mientras haya un proceso listo la CPU no queda ociosa (DoD de S4.1). En `cpu_intensivo` el tiempo total es 159 = CPU total para todo `q`. Las pequeñas variaciones de `io_intensivo` y `mixto` (±3 %) se deben a cómo el orden de despacho solapa la E/S con la CPU, no a trabajo extra.
3. **Con costo de cambio, el quantum pequeño penaliza el throughput.** Con `q = 1` hay 157–170 despachos; con `c = 0.5` el throughput efectivo cae 16 % (`io_intensivo`), 25 % (`mixto`) y 30 % (`cpu_intensivo`) frente a `q = 16`. Es el compromiso clásico: el quantum debe ser grande respecto al costo del cambio de contexto.
4. **Si el quantum supera la ráfaga de CPU, RR se comporta como FCFS.** En `io_intensivo` la ráfaga máxima es 4 ticks: desde `q = 4` todas las métricas son idénticas. En `mixto` ocurre desde `q = 8`. Silberschatz recomienda que alrededor del 80 % de las ráfagas sean menores que el quantum; con E/S frecuente basta un quantum pequeño para no desalojar a los procesos interactivos.
5. **La E/S frecuente deja la CPU ociosa.** `io_intensivo` solo alcanza 82–84 % de utilización: a veces todos los procesos están bloqueados. Ningún quantum lo corrige; haría falta más multiprogramación (más procesos listos) o E/S más rápida.
6. **El retorno no es monótono.** En `cpu_intensivo` baja de 114.7 a 87.6 ticks con `q = 16`, porque los procesos cortos terminan sin ser desalojados tantas veces; en `io_intensivo` el retorno queda dominado por los ~70 ticks de E/S promedio de cada proceso, que ningún quantum reduce.

**Conclusión:** para cargas con E/S frecuente conviene un quantum ligeramente mayor que la ráfaga típica de CPU (aquí `q ≈ 4`): conserva respuestas bajas (4.5 ticks en `io_intensivo`), evita desalojos innecesarios y reduce los despachos a menos de la mitad respecto de `q = 1`.

**Limitaciones:** E/S sin contención de dispositivo, costo de cambio analítico y cargas sintéticas de 10 procesos. La conclusión cualitativa coincide con la teoría; los valores absolutos dependen de la carga.
