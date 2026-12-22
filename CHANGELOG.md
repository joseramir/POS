# Changelog - POS (posXP)

Registro de cambios relevantes del proyecto principal `pos`.
Formato de fecha: AAAA-MM-DD.

---

## 2026-12-22 - Cobradora: si el envio fallaba despues de aplicar promos, la fiscal salia sin el descuento

Caso real (19/12): un ticket de 40 articulos por $77.503,76 con la promo 45 (50 %,
$38.751,88). El cajero mando el ticket a la cobradora, el envio fallo y lo cobro en la misma caja con
MercadoPago-QR por $38.751,88 (el total con descuento). La fiscal recibio los articulos **sin** el renglon del
descuento: el pago respondio saldo 38751.88 y el ticket cerro igual por $77.503,76. En el trans no quedo ni el
func 4 del descuento ni el func 26 de la promo.

### Causa

`EnviarACobradora()` (`MPAGO.CPP`) llama a `ApliPromoCobra()`, que simula y **aplica** las promos (traza
`Para aplicar importe descto` antes de la pantalla de pagos, sin `PROMOSIM - fin`). Si el envio falla,
`DescartaEnvioCobradora()` (de 2026-10-10) borra del trans lo que agrego el envio, pero no deshacia lo que ese
procesamiento ya habia dejado en memoria:

- `xTotal`: `ProcPlu` ya habia restado el descuento -> la pantalla de pagos pedia el total con descuento.
- `tablaPromosAplicadas` (`ProcPromo`): la promo quedaba como aplicada -> `CalcularPromosAntesMP()` y
  `AplicarPromociones()` la salteaban y el descuento no se volvia a grabar.
- `AcumDesctoPromo` (el `AHORRO` impreso), los acumuladores de IVA y el comprobante del webapi.

La fiscal se arma desde el trans, por eso salio a precio lleno. Ademas, el `catch` no dejaba el motivo del
fallo en ningun lado.

### Cambio

- `DescartaEnvioCobradora()`: despues de borrar, rearma la memoria desde el trans que quedo, como
  `ReprocTransMayor()` (`ResetPOSAcumInternal()` + `ReprocActualTran()` de cada registro con
  `globalRedraw`). Conserva a mano lo que no esta en el trans: `idParking`, `xPrecEcom`,
  `validadoCierreEstacionamiento`, `numsecuencia` y el vendedor del comprobante del webapi. Traza:
  `COBRADORA - Envio descartado: <n> registros borrados; venta $<antes> -> $<despues>, descuento de promos
  $<antes> -> $<despues>`.
- Nueva `LogFalloCobradora()`: `COBRADORA - Fallo el envio (<rama>): <mensaje de la excepcion>` en el `catch`
  de `FACTSQL`, en el `!SendToFact` y en el `catch` de `WFACT`.

### Validar

- Ticket con promo enviado a cobradora con el envio fallando (por ejemplo, sin conexion al SQL): en el log
  las dos trazas nuevas, la venta vuelve al total sin descuento, y al cobrar en la caja aparecen
  `PROMOSIM - simula`/`fin` y `Para aplicar` otra vez; a la fiscal llega la linea `m|...` del descuento y la
  respuesta del pago es saldo 0.00.
- Envio que sale bien: sin cambios.

### Pendiente

- Regularizar el ticket del caso real (fiscal $38.751,88 por encima de lo cobrado): contabilidad.
- El motivo del fallo del 19/12 no se sabe: buscar `ErrorSql.txt` de esa caja.

---

## 2026-12-22 - Cliente con varias reparticiones: la promo de la reparticion elegida no descontaba

Caso real (caja de prueba): un cliente con las reparticiones 8 y 17, factura B 132. El cajero eligio
la 8 en el combo y la promo de la 8 (`promo11`, `marcacli = 8`, `DESC_TOTIVACC`) no hizo el descuento. En el
log: `reparticion: 17` -> `Reparticion elegida por el cajero: 8` -> otra vez `reparticion: 17` ->
`Saldo Promo del cliente 0.00`. En el trans el registro 9999 quedo con la 8.

### Causa

`ForceCC()` (`MPAGO.CPP`) graba en el registro 9999 la reparticion elegida, pero antes `ProcCCOnln()`
revalida la cuenta con `vCCcod()`, que siempre deja en `Dump::actCliente` la fila de la 17 (preseleccion de
`caa3581`). `ProcMpag` devolvia `ClienteBenef` a la 8, asi que la promo entraba, pero `F_DescTotalIva2` lee
el saldo con `LeeSaldoPromoCli(cod, actCliente->Repa)`: el de la 17, en 0 -> descuento 0. Con la fila de la
17 quedaban tambien el consumo que se descuenta al cerrar (`ActualizaConsumoCli`) y la descripcion de la
reparticion que va al webapi. Al reprocesar el dump pasaba lo mismo.

### Cambio

- `ProcMpag`, registro 9999: si la fila activa no es la reparticion del registro y la lista de
  reparticiones del cliente (`Dump::repasCliente`) la tiene, pasa a esa fila y llama a `LeeCCDatos()`
  antes de copiar los datos del registro (que siguen mandando). Traza:
  `CLIENTE - Reparticion del registro: <repa> (la fila activa era la <repa>)`.
- No cambia la preseleccion de la 17 en el dialogo ni nada para clientes con una sola reparticion.

### Validar

- Cliente 8+17 eligiendo la 8: la traza nueva, `Saldo Promo del cliente` con el saldo de la 8 y el
  descuento de la promo. Eligiendo la 17: sin traza, igual que antes.
- Confirmar que el cliente tenga saldo de caja en la 8 (`spGetClienteRepas <codigo>`).

---

## 2026-12-19 - Uber Eats: el voucher de PedidosYa del ticket anterior salía en el pedido de Uber, y el medio es el 51

CO24 caja 18, ticket 204565 (pedido Uber 3396E, 11:17): salieron dos vouchers, el de Uber Eats sin el ID y
uno de PedidosYa con el nro 2420616683 del ticket anterior (204564, PedidosYa).

- PedidosYa del ticket anterior: al fichar, `dplu.ppuntual` solo se asignaba si había nro de PedidosYa.
  `dplu` es global y conservaba el nro del ticket anterior; `ProcPlu` lo copiaba a `NumPedEcommerce`, el
  ticket de Uber quedaba como pedido de PedidosYa (columna `FECHA_Z` de sus func 4 y func 2) y al cierre
  salía el voucher `nrovou-ecomm`. Pasaba también en las cajas PedidosYa si el cajero cancelaba con Esc
  el nro de pedido. Ahora se asigna siempre: 0 si el ticket no tiene pedido de PedidosYa.
- ID de Uber vacío: en `mpagos.dbf` el medio de Uber Eats es el **51** y la caja esperaba el 50
  (`mpago-ubereats` por defecto). El pago no se reconocía como de Uber: no se grababa el ID en `NUMERO` del
  func 2 ni se cargaba `@NUMPEDUBER@`. El valor por defecto de `mpago-ubereats` pasa a 51.
- Configuración: en el `[voucher9]` de `mensajes.ini` sacar el `$ ` antes de `@MONTO_PAGO@` (ya trae el signo).

Archivos: `Functions/PLU.CPP`, `Kernel/OPC.CPP`.

## 2026-12-18 - Uber Eats en las cajas de PedidosYa: ID de pedido alfanumérico, medio 50 y voucher

Las tiendas que abren en Uber Eats usan las mismas cajas que PedidosYa (mismos precios, promociones y
operatoria). El nro de pedido de PedidosYa es numérico: se pide al fichar el primer artículo
(`frmIngNumPedido`, solo dígitos), viaja en `NumPedEcommerce` y queda en la columna `FECHA_Z` de los func 4
y func 2 del trans. El ID de Uber Eats es alfanumérico y no entra en ese campo.

- Nueva clave `ubereats=si` en [gral] (activa también `ecommerce`). Al fichar el primer artículo el cajero
  elige **PedidosYa** o **Uber Eats**. PedidosYa sigue igual que antes; Uber Eats pide el ID con letras y
  números (hasta 10, en mayúsculas) y lo guarda en la nueva global `NumPedUber`. `FECHA_Z` queda en 0 para
  Uber, así no se mezcla con los nros de PedidosYa. Sin `ubereats` la caja funciona como hasta ahora.
- El func 2 del medio de Uber Eats (`mpago-ubereats`, por defecto 50) lleva el ID en la columna `NUMERO`
  (`ProcMpag`). Al reprocesar el dump tras un reinicio, el ID se recupera de ahí.
  Sin ID, `NUMERO` se graba vacío: antes arrastraba la global `c_numero`, que con un cliente elegido trae
  su CUIT/DNI (ya grabado en el func 2 medio 9999), y al reprocesar se habría tomado como ID de Uber.
- El func 4 no tiene dónde guardar el ID: si la caja se reinicia antes de cobrar, se vuelve a preguntar
  la plataforma en el próximo artículo, o el ID al cobrar con el medio de Uber Eats. Si el cajero no lo
  ingresa, queda `AVISO - UBEREATS - Cobro con el medio de Uber Eats sin ID de pedido` en el log.
- El voucher es el del campo `VOUCHER` del medio 50 en `mpagos.dbf` (7): lo imprime `PrintMpag()` al
  registrar el pago. La nueva variable `@NUMPEDUBER@` se carga en `ProcMpag`, antes, y siempre (vacía si no
  hay ID) para no arrastrar el ID del ticket anterior. En el log quedan `UBEREATS - ID de pedido: ...` y
  `UBEREATS - Pago medio 50 del pedido '...'`.
- Configuración por caja: `ubereats=si` en [gral], el `[voucher7]` de Uber Eats en `mensajes.ini` y el
  medio 50 en `mpagos.dbf` con el perfil de la caja en `CAJAS`. Ojo: el 7 es también el voucher de
  MercadoPago aprobado (`voucher-devmerpago` - 1) en los `mensajes.ini` que lo tienen.

Archivos: `Forms/frmIngNumPedido.h`, `Functions/PLU.CPP`, `Functions/MPAGO.CPP`, `Kernel/DUMP.CPP`,
`Kernel/OPC.CPP`, `Functions/VARIAB.CPP`, `Include/OPC.H`.

## 2026-12-10 - Promo CUOTA_SININT: cuota 3 sin interés solo si el ticket entero es de la promoción

La acción `CUOTA_SININT(monto, cuota)` de `promo.ini` (promo de 3 cuotas sin interés para las tarjetas 2
Mastercard y 7 Visa de `tjonline.dbf`) solo aceptaba las cuotas 13 y 16: con `CUOTA_SININT(VTA,6)`, como está
la promo 279, no hacía nada. Cuando aplicaba, los formularios de tarjeta (`frmTarjVerifone.h`,
`frmPrismaECR.h`, `frmCloverECR.h`, `frmTarjSmartPointMp.h` y `PagoDatosTarj.h`) sacaban el recargo si el pago no superaba el
monto de la lista. Tenían tres problemas:

- Con un ticket mezclado (artículos de la lista y otros) también le sacaba el interés a lo que no estaba en la promo.
- Si el pago superaba el monto, el recargo se cobraba sobre todo lo que faltaba pagar del ticket, no sobre el
  excedente.
- El monto no se descontaba al usarlo: varios pagos chicos salían todos sin interés.

La premisa comercial es que los materiales de la promo van en un ticket aparte. Ahora:

- `CUOTA_SININT` acepta cualquier cuota (la promo usa la 3) y solo se carga si el monto de la lista cubre el
  total de los artículos del ticket (cantidad x `VUELTO`/100, sin anulados ni renglones en negativo). Si hay
  algún artículo fuera de la lista, no se aplica a nadie. Deja en el log una línea `CUOTASININT - aplica ...`
  o `CUOTASININT - NO aplica ...` con los dos importes.
- En los formularios, una tarjeta 2 o 7 en esa cuota va con recargo 0 (el ticket entero es de la promo). Se
  agregó también a `TarjOnlineTouch.h`, que no lo tenía.
- Las globales `tresSinInteres`/`seisSinInteres` pasan a ser `cuotaSinInteres`/`montoSinInteres`.

Configuración: la promo tiene que decir `CUOTA_SININT(VTA,3)`; en `cuotar.dbf` la cuota 3 de las tarjetas 2 y 7
debe mantener su recargo normal (lo saca el POS cuando aplica la promo).

---

## 2026-12-08 - Voucher de PedidosYa: la tecla de vendedor mayorista lo apagaba hasta reiniciar

CO09 caja 9 (caja PedidosYa, perfil PY), 08/12/2026: de 12 pagos con el medio 29 (Pago Online PY) el voucher
`[voucher6]` (`@NUMPEDECOMM@`) salio en 9. Faltaron los tickets 109725, 109726 y 109727 (11:44 a 12:02), todos
con numero de pedido en el trans. Antes, a las 11:20 y 11:26, el cajero pulso la tecla 117 (F6), que en
`comodin.def` es `VENDMAY` (funcion 38, `IngVendedorMayor`), y salio con Esc. Despues del reinicio de las
12:55 el voucher volvio a salir.

### Causa

- El voucher de ecommerce/PedidosYa no depende del campo `VOUCHER` de mpagos.dbf: lo apila el cierre del
  ticket (`DUMP.CPP`) si `(EsEcommerce || janisEcom) && NumPedEcommerce > 0 && !IngNroVdor`.
- `IngNroVdor` es la opcion `ing-vendedor` del ini y se lee solo al arrancar. `IngVendedorMayor`
  (`VendedorMayor.cpp`) la ponia en `true` antes de abrir el dialogo, aun si se cancelaba, y nada la volvia
  a `false`: desde ese momento ningun ticket imprimia el voucher hasta reiniciar el POS.
- Preexistente (desde el commit inicial).

### Cambio

- `VendedorMayor.cpp` (`IngVendedorMayor`): ya no toca `IngNroVdor`. El vendedor sigue viajando por
  `nroVendMay`, que se limpia en cada ticket.

### Notas

- `IngNroVdor` solo se usa en esa condicion: el cambio solo se nota en cajas con `ecommerce` o `janisEcom`
  que tengan la tecla `VENDMAY` y la usen; ahora imprimen el voucher siempre. Para una caja que no deba
  imprimirlo sigue valiendo `ing-vendedor=si` en el ini.

---

## 2026-12-02 - Webapi de ventas: la anulacion del primer articulo con vendedor mayorista no viajaba

CO12 caja 1, ticket 244182 (21/11/2026): el material 7228 x 450 ($809.550) se anulo y en el trans quedo bien
(`ANULADO=T`, correccion F6 con `POSI=966`), pero viajo al webapi de ventas como NO anulado. Era el primer
articulo del ticket y llevaba vendedor mayorista.

### Causa

- `ProcPlu` (`PLU.CPP`) graba el articulo y, si hay vendedor mayorista, enseguida el registro F40 del vendedor.
  Despues arma el `DetalleDoc` con `NroReg = tDbf.Recno()`, que para entonces es el recno del F40 (967) y no
  el del articulo (966).
- La pantalla no fallaba porque `WriteTickTmp` usa `numRecFunc4`: el cajero veia la linea bien y la
  correccion se grababa con `POSI=966`. `ProcCorri` (`CORRI.CPP`) llama `docActual->AnularItem(966)`, que no
  encuentra ningun item con ese `NroReg` y no marca nada.
- Solo el primer articulo de un ticket con vendedor mayorista (el F40 se graba una vez). Si el ticket se
  reprocesaba (reinicio, cambio de precio mayorista) el detalle se rearmaba bien desde el trans.

### Cambio

- `PLU.CPP` (`ProcPlu`): el recno del articulo se guarda justo despues de `WriteDump(p)`, antes del F40, y es
  el que va a `NroReg`. En el reproceso (sin grabar) sigue `tDbf.Recno()`, que ya es el propio renglon.

### Notas

- Los tickets que ya viajaron asi quedan con el articulo como vendido en el webapi. Se identifican en el
  trans: tickets con F40 cuyo articulo anterior al F40 tiene `ANULADO=T`.
- Requiere compilar posXP con VS2008.

---

## 2026-12-02 - Prisma (Newland serie/DLL), PrismaECR y Clover: tope de extracash por medio de pago

Las pantallas `frmTarjVerifone.h` (Newland), `frmPrismaECR.h` (PrismaECR) y `frmCloverECR.h` (Clover) mandaban a la terminal el extracash
que tecleaba el cajero sin ningun control (solo `MaxLength = 10` del campo; con credito el campo queda en 0).
Los campos `minextrac` / `maxextrac` de mpagos.dbf solo los usaban `frmCupones.h` (Posnet) y `TarjOnlineTipre.h`.

### Cambio

- `ValidaLapos()` de las tres pantallas: con extracash > 0 busca el medio de pago de la tarjeta elegida
  (`BuscarMpag(CodMpagoAlbe)`) y:
  - `maxextrac` en 0 (o medio no encontrado) -> "El medio de pago NO permite extraccion";
  - fuera de `minextrac`..`maxextrac` -> "Monto de extraccion INVALIDO. MIN $ = ..., MAX $ = ...";
  - texto que no es un numero o negativo -> "Monto de extraccion INVALIDO".
  El valor validado queda en `ImporteCashBack`, que es el que se manda a la terminal.

### Notas

- Antes de desplegar, revisar en mpagos.dbf que los medios de debito que deben permitir extraccion tengan
  `maxextrac` cargado: con 0 la extraccion queda bloqueada.
- Requiere compilar posXP con VS2008.

---

## 2026-12-02 - Precio mayorista: importe del renglon grabado en $1 (IMP='1.') y cobrado de menos

CO24 caja 14, ticket 214156 (01/12/2026 11:42): material 50667 x 3 a $1313.45 quedo en el trans con
`IMP='1.'` e `IMPIVA=0.17`; el precio unitario (`VUELTO=131345`) estaba bien. La fiscal arma el item con
cantidad x precio unitario y facturo $686251.77; el POS suma los IMP y cobro $682312.42 por Visa. La fiscal
contesto el pago con saldo pendiente 3939.35 y el POS cerro igual: **$3939,35 sin cobrar**. Fue la unica
linea de las 1063 del trans con IMP distinto de cantidad x precio.

### Causa (probable, no confirmada)

- Fuera del fichado (`store()`, siempre `%12.3lf`), el campo `imp` del trans solo lo escriben
  `ReprocTransMayor` y `MostrarMayorEnPantalla` (`FACTU.CPP`), y lo hacian con el buffer GLOBAL `msg`
  entre el `sprintf` y el `tDbf.Replace("imp", msg)`. Despues releian el importe del trans para el iva
  SAP. Otro hilo escribiendo `msg` en ese momento explica el IMP y el IMPIVA del caso. No se identifico
  que hilo. El paliativo PRECIO0 no lo cubria: el precio leido era correcto.

### Cambio

- `FACTU.CPP`: funcion nueva `ParchaRenglonMayor()` con la reescritura del renglon (precio unitario,
  importe, iva SAP y renglon en pantalla) en buffers LOCALES; la usan `ReprocTransMayor` y
  `MostrarMayorEnPantalla` (antes el bloque estaba duplicado). El iva SAP se calcula sobre el importe
  calculado, no sobre lo releido del trans, con la estructura auxiliar en cero (`memset`).
- Traza `IMPMAL` en el log: despues de grabar se relee el importe; si no es cantidad x precio se deja la
  traza (recno, codigo, cantidad, precio, esperado y grabado), se vuelve a grabar y, si sigue mal, otra traza.

### Notas

- El POS no controla el saldo pendiente que devuelve la fiscal al registrar el pago (queda propuesto).
- Requiere compilar posXP con VS2008. Despues de desplegar, buscar `IMPMAL` en los log*.pos.

---

## 2026-11-21 - Autocobro: QR pagado con tarjeta grababa el func 2 sin numero de autorizacion

CO27 caja 11 (autocobro), 20/11: 14 de 42 registros `func = 2` con la autorizacion vacia
(`**008529,0000,N,01,...,162,,4395,...,1`). Todos eran pagos QR (`esqr = 1`) que el Newland informo con una
tarjeta real (medios 17, 6, 5, 2). La respuesta `QRZ` si traia la autorizacion (ej. `644078`) y
`ProtocoloTrxPrisma.GetRtaQrModo` la leia bien; los QR que quedan como tarjeta QR (medio 9) y los pagos que
no son QR no tenian el problema.

### Causa

- `TarjOnlineTouch.h` armaba la lista de tarjetas (`ShowTarjeta`) sin cargar `LongAuto`, que queda en 0
  (default de la propiedad). `frmTarjVerifone.h`, `frmPrismaECR.h` y `frmCloverECR.h` si lo cargan.
- En el QR, al identificar la tarjeta real que informo el Newland, se copia `unitem->LongAuto` (0) sobre el
  `longaut` correcto del QR.
- `mpago_2` (`MPAGO.CPP`) recorta la autorizacion a los ultimos `longaut` caracteres:
  `Substring(Length - 0)` = cadena vacia.

### Cambio

- `TarjOnlineTouch.h`: `actprisma->LongAuto = def->longaut;` al armar la lista, igual que en las otras
  pantallas.

### Notas

- La autorizacion completa si llegaba al `PagoDoc` del webapi (se carga antes del recorte), a `dbVerifone.db`
  y al log de Prisma: solo faltaba en el trans. Los casos previos se pueden completar desde ahi.
- Requiere compilar posXP con VS2008.

---

## 2026-11-12 - Medios de pago: una sola mpagos.dbf para todas las cajas (perfil-caja + columna CAJAS)

Cada tipo de caja tenia su propio `mpagos.dbf` (ecommerce y PedidosYa lo reemplazaban por `mpagosecom.dbf` /
`mpagospy.dbf`, la cobradora por `mpagosc15.dbf`). Ademas de mantener cuatro tablas, el arqueo y la zeta
recorren solo los medios de la tabla local: el teorico de un medio de otra caja que no estaba en la tabla
(`CalculateExpandedZeta`, `IncorporaVentaRemota`) se perdia sin aviso.

### Cambio

- `datgral.ini` `[gral]`:
  - `perfil-caja` = `MI` (minorista), `MA` (mayorista), `EC` (ecommerce), `PY` (PedidosYa). Sin la clave la
    caja ofrece todos los medios (como antes) y deja `AVISO - perfil-caja sin configurar` en el log de arranque.
  - `mpagos-habilitar` = lista de codigos (`22` o `22,40`) que la caja ofrece aunque `CAJAS` no incluya su
    perfil. Es para la cobradora (perfil `MA` + `mpagos-habilitar=22`, Noa Express Sin Rec), sin un perfil mas.
- `mpagos.dbf`: columna nueva `CAJAS C(12)` con los perfiles separados por coma; vacia = todas las cajas.
  Una tabla sin la columna se comporta como antes.
- `MPAGO.CPP`: `LoadMpag` sigue cargando TODOS los medios y marca `mpag_::habilitado`. Solo se filtra lo que
  el cajero elige para cobrar: la pantalla de pago (`TotalExtendido`) y las teclas directas (`mpago_`, el
  medio no habilitado se trata como si no estuviera en la tabla). El arqueo, la zeta, los reprocesos y los
  teoricos de otras cajas ven todos los medios. Log de arranque: `MPAGOS - perfil-caja=.. no ofrecidos: ..`.
- `FUNCS.H` / `DUMP.CPP`: el registro `func = 3` (fin de ticket, fiscal y no fiscal) graba el perfil en la
  columna `LOCAL` (`CNLVTA` es del proceso de SAP y no se toca). `TransSql/Exporta.cs` ya copia `LOCAL`.
- Tabla unificada armada desde `mpagos.dbf` (valores de los codigos 1, 2, 3, 4 y 17 tal como estan ahi) + los
  exclusivos: 22 de C15 (`CAJAS=XX`), 29 y 46 de PY, 31 y 34 de Ecom; 13 `MI,MA,PY`; 16 y 48 `MI,MA`;
  32 `MI,MA,EC`. Cambia para Ecom el limite de gaveta del efectivo (8.000 -> 200.000), para PY la extraccion
  maxima de debito (30.000 -> 170.000) y para C15 las denominaciones del arqueo y el tipo de Naranja (T -> E).

### Despliegue

Primero el posXP nuevo y `perfil-caja` (y `mpagos-habilitar` en las cobradoras) en cada caja; recien despues
la `mpagos.dbf` unificada. Con el posXP anterior la tabla unificada mostraria en todas las cajas los medios
exclusivos (22, 29, 31, 34, 46). Sin compilar ni probar.

---

## 2026-11-12 - Newland (serie): limite de espera en anulacion/devolucion y rechazo tomado como anulada

Dos defectos en `AnularTarjetaPrisma` (anulacion/devolucion de Prisma/Newland), vistos en la prueba del 12/11:

1. Sin limite de espera: la anulacion/devolucion corre en el hilo principal con `SendMsg("Buscando para
   Anular")`, sin Esc, y `Comunicar()` espera la respuesta (despues del ACK al comando) sin temporizador. Si
   el Newland no contesta, la caja queda colgada hasta cerrarla (12/11 10:08, DEV del cupon 129).
2. Un rechazo se tomaba como anulada: el C++ decide con `rta->CodigoRespuesta`, que `GetTransaccion` carga
   con la respuesta de la VENTA ORIGINAL (0). `HacerDevolAnul` ante un rechazo solo ponia `MensajeError`, sin
   `ConError`, y la caja mostraba "Se Anulo la operacion" y llamaba a `GrabarAnulacionPrisma`.
   Ademas, con `ConError` la caja no mostraba nada.

### Cambio

- `TJOCommon/Prisma/OperarTrxPrisma.cs`: `TESPERA_ANUL_DEV` = 180 s de espera de la respuesta, solo para
  ANV/DEV por serie (la venta sigue sin limite, con Esc; el modo DLL tiene su propio timeout). Al vencer:
  `ConError`, "SIN RESPUESTA. VER EN EL NEWLAND SI SE HIZO, NO REPETIR" y traza en LogPrisma. Rechazo de
  ANV/DEV: `ConError` + "RECHAZADA: <mensaje del host>".
- `SRC/Functions/TjOnline.cpp`, `AnularTarjetaPrisma`: con `ConError` muestra "No se pudo Anular" y el
  motivo. Necesita compilar posXP; con el posXP anterior y la DLL nueva el rechazo ya no se graba como
  anulacion, pero la caja vuelve sin aviso.
- Sin probar el corte por tiempo ni el rechazo.

---

## 2026-11-12 - Newland (serie): codigo de comercio con ceros en la devolucion (DEV sin respuesta)

Prueba del 12/11 10:08 por serie (con el linemode `'1'` del 11/11): devolucion del cupon 129. El Newland da
ACK al comando DEV, procesa la devolucion y NO le manda la respuesta a la caja, que queda para siempre en
"Buscando para Anular" (hubo que cerrar el POS). La misma devolucion con la app oficial de Prisma
(`vpiPCAPP.log`, 13:38) contesta `DEV000` a los 23 s. Comparando byte a byte, la unica diferencia de
contenido es el codigo de comercio: la DLL oficial (`CmdRefund`) lo manda con ceros a la izquierda
(`000000037124153`) y la caja con blancos a la derecha (`37124153       `), copiado de la venta. En la
VEN la DLL tambien usa blancos, por eso la venta nunca fallo.

### Cambio

- `TJOCommon/Prisma/ProtocoloTrxPrisma.cs`, `GetMensajeDevolucion()`: `CodigoComercio.Trim().PadLeft(15, '0')`.
  VEN y VEC no cambian.

### Probado el 12/11 (terminal de prueba, serie)

- 10:56 venta EL $1.428,90 cupon 134, 10:57 cierre de lote, 10:58 DEV del 134: ACK y `DEV000` a los 22 s
  (cupon 135, B48869). En `dbVerifone.db` el 134 queda Estado=2 y se agrega el 135 con Estado=3.
- Queda abierto: la DEV del cupon 129 de las 10:08 sigue con Estado=0 en `dbVerifone.db`.

---

## 2026-11-11 - Newland (serie): linemode '1' en vez de 0x01 (NAK con LRC 0x03)

Causa del NAK del Newland con tarjeta EL (1 de cada 16 ventas, caja 7, ver 2026-09-16): el campo
`linemode` (online) se mandaba como el byte 0x01, tal como dice el manual de protocolo v1.1 (`\x01`).
La app oficial de Prisma y su DLL (`VpiPc_32.dll` 3.1.0.3, `char linemode; Online(1)`) mandan el
caracter `'1'` (0x31). Comparando byte a byte el `vpiPC.log` de la caja contra el de la app oficial
(`vpiPCAPP.log`), era la UNICA diferencia del paquete VEN. Con 0x01 algunos paquetes cerraban con LRC
0x03 (= ETX) y la terminal no daba ACK; con `'1'` el LRC se corre en 0x30 y no puede dar 0x03
variando montos o factura (solo digitos).

### Cambio

- `TJOCommon/Prisma/ProtocoloTrxPrisma.cs`: `LineModeChar()`; VEN, VEC y DEV mandan `'1'` para online.
  Lo mismo en el modo DLL (`ViaDllPrisma.LineModeDll()`).

### Probado el 11/11 (terminal de prueba, EL $1.500,05 factura 9999, comercio 37124153)

- Con 0x01: paquete `01 03 03`, sin ACK (2/2 por DLL, como el 16/10 por serie y DLL), 909.
- DLL con `'1'` (16:46): `31 03 33`, ACK, aprobada B14697 cupon 129.
- **Serie con `'1'` (16:58): `31 03 33`, ACK, aprobada B15892 cupon 130 lote 2**, registrada en
  `dbVerifone.db` y en el pago.
- Falta: una venta con otra tarjeta (VI), venta con extracash y devolucion; confirmar con Prisma el valor
  (sus dos manuales se contradicen).

---

## 2026-11-05 - Lineas de descuento de promos con basura en precpuntual: "ERROR - en funcion mpago"

CO15 caja 15, 05/11 11:41, FB 10033 ($699.800, MercadoPago QR, cliente repa 17): despues de cerrar el fiscal la caja
se reinicia con "ERROR - en funcion mpago, de tipo c++" y no salen el voucher de MercadoPago ni los de las promociones
(Unilever). En `errormain.txt`: "Error de desbordamiento aritmetico al convertir numeric al tipo de datos numeric" en
`TransSql.WriteSqlTrans.InsertPlu` <- `WriteEOPFiscal` <- `ProcMpag`. Son 60 casos en esa caja, todos desde el
14/09/2026 (antes de esa fecha no hay ninguno en `InsertPlu`).

Causa: las lineas de descuento que arman las promociones (`struct DDplu_ plu;` local, en el stack) no inicializan
`precpuntual` (ni `dun14` y otros). Hasta `c2485d6` (precio puntualizado, 09-01) `@ticket` iba en cero fijo; desde
ese commit va `item.PrecPuntual` y la basura del stack llega a la columna `ticket` de Trans en SQL y la desborda. En el
`trans.dbf` del caso la linea del PLU 28392 (descuento de $63.000) tiene `TICKET=39576576`. La excepcion corta
`ProcMpag` despues del fiscal y antes de los vouchers. Ademas, con basura positiva `ProcPlu` pone
`ticketPrecPuntual = true` y apaga las promociones del resto del ticket (y la cobradora lee el mismo valor de vuelta).

- `SRC/Functions/Plugin.cpp` (las dos lineas de descuento), `SRC/Functions/PluginFuncs.cpp` y
  `SRC/Functions/PROMOS.cpp`: `memset(&plu, 0, sizeof(plu))` al declarar la `DDplu_`.

### Pendiente

- Sin compilar ni probar en caja. Confirmar el tipo de la columna `ticket` de Trans en la base de la cobradora.

---

## 2026-11-01 - PrismaECR: "NO REINICIE LA CAJA" y espera de 5 minutos

Los cajeros reinician la caja si la pantalla sigue en "procesando" despues de unos 2 minutos. Eso corta la espera del
cambio anterior, y al volver a cobrar se repite el camino de los cobros perdidos (ahi protege el 409 del PR #2 del
Gateway, que es la pieza principal).

- `TJOCommon/PrismaECR/MsgAlertPrismaECR.cs`:
  - Cuando el pago no se pudo cancelar, la pantalla muestra "NO REINICIE LA CAJA" (en rojo) y "Esperando la
    terminal, quedan N s"; se oculta el "ESC para cancelar", que en esa etapa no hace nada. El texto anterior no
    entraba en el label.
  - `SEG_MAX_SEGUIMIENTO_PAGO` baja de 600 a 300 s desde la solicitud. En 60 dias de produccion el 99 % de las
    ventas se aprueba antes de 91 s, y en los 24 cobros perdidos Payway confirmo entre 65 y 287 s (uno a los 660 s,
    que lo sigue cubriendo el Gateway con sus 10 minutos).

### Pendiente

- Sin compilar el POS ni probar en caja (la carpeta PrismaECR compila con csc).

---

## 2026-11-01 - PrismaECR: un pago que no se puede cancelar se sigue hasta el resultado final

Entre junio y octubre hubo 24 ventas cobradas por Payway sin venta en la caja ($1,6M, las devoluciones las gestiona
Tesoreria). A los ~150 s la caja daba "Tiempo excedido", pedia cancelar sin mirar la respuesta y quedaba libre para
cobrar de nuevo. Pero el cliente ya estaba operando el Newland, Payway no aceptaba la cancelacion y el pago anterior
se aprobaba sin que nadie lo registrara. Con ESC pasaba lo mismo si la cancelacion fallaba.

- `TJOCommon/PrismaECR/MsgAlertPrismaECR.cs` (`ShowMsgProcesaVenta`):
  - La cancelacion (por tiempo, a las 60 consultas, o por ESC) la hace ahora el hilo que consulta el estado. Si se
    cancela, termina como antes. Si no se puede cancelar (409 del Gateway o cualquier error), sigue consultando
    hasta un estado final, como maximo 10 minutos desde la solicitud (`SEG_MAX_SEGUIMIENTO_PAGO`). Si se aprueba,
    la venta se registra en el ticket como cualquier cobro. Si vence sin resultado: "Verificar en la terminal antes
    de volver a cobrar".
  - Un error en la consulta de estado ya no corta en la primera falla: se abandona tras 5 errores seguidos
    (`MAX_ERRORES_CONSULTA_PAGO`).
  - El ESC ya no llama a la cancelacion desde otro hilo: avisa al hilo de consulta (`pedidoCancelarPago`).
- Anulaciones y cierres de lote sin cambios.
- Complementa el PR #2 del Gateway PrismaECR (409 cuando el pago anterior no se puede cancelar, y seguimiento del
  pago hasta 10 minutos). Sin ese PR (Gateway master 37f0d57) la venta igual se registra si Payway la resuelve antes
  de los 5 minutos desde la solicitud; despues el Gateway la marca ERROR y la caja muestra "resultado desconocido".
  En los 24 casos Payway confirmo entre 65 y 287 s, salvo uno a los 660 s. Con el PR la ventana pasa a 10 minutos y
  el GET devuelve PENDIENTE hasta el estado final.

### Pendiente

- Sin compilar el POS ni probar en caja (la carpeta PrismaECR compila con csc).
- Si el cajero apreto ESC para corregir cuotas y el pago se aprueba igual, queda registrado con los datos
  originales: hay que anularlo y volver a cobrar.
---

## 2026-10-29 - Clover: opciones del menu de anulaciones segun ecrclover

- `CORRI.CPP` (`corriall_`): las opciones "Anula Tarjeta Clover", "Devolucion Clover", "Reimprime Recibo Clover" y
  "Resumen del dia Clover" (que estaban comentadas) se muestran solo si `ecrclover` esta activo en `[layout]`.

### Pendiente

- Sin compilar ni probar.

---

## 2026-10-29 - Arqueo de cajero: hora de inicio y fin en el trans

Para saber cuanto demora cada arqueo. Los registros del arqueo (func 14, uno por medio y el 999 TOTALES) llevan
ahora el momento en que empezo y el momento en que el cajero termino de contar.

- `FUNCS.H` (`DDecla_` / `xxDDecla`): `fechaIni`, `horaIni` y `horaFin` al final del struct, en columnas que el
  func 14 no usaba (no cambia el esquema del DBF):
  - `FECHA_Z` = fecha de inicio (AAAAMMDD)
  - `ZETA` = hora de inicio (HHMMSS)
  - `POSI` = hora de fin (HHMMSS), al elegir "Grabar y Salir"
- `CAJERO.CPP` (`CierraCajero`): toma el inicio antes de abrir la pantalla de recuento (`FullArqueo`), ya elegido
  el tipo de arqueo, y el fin cuando vuelve.
- Las columnas genericas `FECHA` / `HORA` siguen siendo las de grabacion del registro (despues de calcular los
  teoricos e imprimir). Si el arqueo cruza la medianoche, la fecha de fin es `FECHA`.
- Los registros 14 anteriores traen 0 en las tres columnas. El detalle (func 22) no cambia.
- Impresion: despues de `DIFERENCIA FINAL` sale `DURACION ARQUEO.:  HH:MM:SS` (con `muestra-arqueo`, tambien en
  la pantalla).

### Pendiente

- Sin compilar ni probar.

---

## 2026-10-29 - Venta por codigo interno habilitada por el supervisor durante el ticket

En los mayoristas `venta-codinterno=no` ([gral] de `datgral.ini`) obliga a fichar por scanner/EAN los articulos
con `vta_codigo = F`. Ahora, si se pasa la tarjeta del supervisor (caja en X1) y se ficha un articulo tecleando el
codigo, la venta por codigo interno queda habilitada hasta que se cierra o se anula el ticket.

- `VARIAB.CPP` / `OPC.H`: `VtaxCodInternoIni` guarda el valor original (-1 = no habilitada).
- `PLU.CPP` (`plu_`): con `conSupervisor`, articulo tecleado y `VtaxCodInterno = 0`, guarda el valor y pone 1.
  Traza `PLU - Supervisor habilita la venta por codigo interno en el ticket [Codigo: ...]`.
- `DUMP.CPP` (`ResetPOSAcum`): devuelve `VtaxCodInterno` a su valor. No va en `ResetPOSAcumInternal`, que el
  reproceso de precio mayorista (`FACTU.CPP`) llama a mitad del ticket. Traza
  `PLU - Fin del ticket: venta-codinterno vuelve a su valor`.
- La habilitacion la dispara cualquier articulo tecleado con el supervisor logueado (tambien uno de
  `superv-arts`, como el 99991).

### Pendiente

- Sin compilar ni probar.

---

## 2026-10-29 - Pantalla: nro de T/F A/B que no correspondia al comprobante que se ficha

El boton de la pantalla (`TI:` / `FB:` / `FA:`) mostraba `NumeroComprobante`, que es uno solo para los tres
tipos. En los mayoristas (impresion diferida) el comprobante se abre recien al cerrar la venta, asi que
durante el fichado quedaba el numero del ultimo comprobante emitido, aunque fuera de otro tipo (por ejemplo
`FB:` con el numero del ultimo ticket comun + 1).

- `POS.H` / `PRINTER.CPP`: `UltNroComprob[3]` con el ultimo numero de 81 (T/F A), 82 (T/F B) y 83 (Ticket),
  `GuardaNroComprob()` y `UltimoNroComprob()`; `LeeNrosComprob()` virtual (vacia en la base).
- `PPR250.cpp`: se guarda el numero en `GetTickNro()` y en las tres aperturas de `PrintEncab()`;
  `LeeNrosComprob()` consulta los tres tipos al final de `CompleteInitialization()` y lo deja en el boot log
  (`Ultimos comprobantes: FA ... - FB ... - TI ...`).
- `MainForm.h` (`leyendaTicket`): muestra el ultimo numero del tipo en curso (+1 con impresion diferida); si el
  driver no lo informa (0), usa `NumeroComprobante` como antes.
- Tipo: con impresion diferida `PrintEncab()` deja `TipoComprobante` en 83 antes de salir (y entre tickets queda
  el del anterior), asi que con el cliente elegido con la tecla de ticket-factura la pantalla decia `TI:`.
  `PrinterFiscal_::TipoComprobanteActual()` lo calcula de `GlobalTF` / `c_condiva` con el criterio de
  `PrintEncab()` (RI, NI y MO -> 81; el resto -> 82; sin cliente -> 83) y `leyendaTicket` lo usa en modo
  diferido. `TipoComprobante` no se toca (lo usan `GetTickNro()`, el dump y el webapi).
- No cambia `GetTickNro()` ni `NumeroComprobante`, que usan vouchers, Prisma, Clover, etc.

### Pendiente

- Sin compilar ni probar.

---

## 2026-10-28 - Balanza: se sacan las trazas del log.pos

Las trazas que se agregaron para el digito cambiado del peso (CO05 caja 9) ya cumplieron su funcion.

- `MainForm.h`: fuera la traza `BALANZA-RX` de `AceptaPesoBalanza` y `GuardaTramaBalanza`.
- `Balanza.cpp` (`pesar_plu`): fuera la traza `BALANZA - peso=..., lecturas=..., trama=[...]`.
- `VARIAB.CPP` / `OPC.H`: fuera el global `UltTramaBal`.
- Queda la clave `balanza-lecturas` en `[hardware]` (default 1) y su logica en `AceptaPesoBalanza`.

### Pendiente

- Sin compilar.

---

## 2026-10-24 - Balanza: traza de cada lectura recibida

CO05 caja 9, 23/10: mismo patron que el 22/10 en tres pesadas (8626 con 40,160 kg en vez de 0,160 y con
8,630 en vez de 0,630, los dos corregidos antes de cobrar; 8615 con 8,470 kg, cobrado, a verificar). Siempre
un digito de la parte entera con un bit de mas. Segun la caja, la pantalla mostraba bien el peso y el ticket
salio mal. Pantalla y ticket usan la misma variable (`pesoLeido`), pero la pantalla muestra la ultima lectura
y `pesar_plu` toma la que haya al tocar la tecla: para que difieran tiene que llegar otra lectura en el medio.

- `MainForm.h` (`AceptaPesoBalanza`): traza `BALANZA-RX - trama=[...] -> peso` cada vez que llega una lectura
  con un peso distinto del anterior (se reinicia al borrar el peso despues de pesar). Con la Systel, que
  repite el mismo valor, no llena el log.

### Pendiente

- Sin compilar ni probar. Cambiar el adaptador serie/USB o el cable de la balanza de CO05 caja 9.

---

## 2026-10-23 - Balanza: peso con un digito cambiado (9,165 kg en vez de 1,165)

CO05 caja 9, 22/10 21:51: la manzana 8871 se peso con la balanza y entro 9,165 kg ($45220,02) en vez de
1,165 kg; se anulo con NC y se refacturo. El POS calculo bien con el peso que leyo (campo TELEFONO del trans
= 9.165). La diferencia es de 8 kg exactos: entre '1' (0x31) y '9' (0x39) cambia un solo bit, tipico de un
error de transmision en la linea serie. El puerto de la balanza no usa paridad y el POS tomaba como peso
cualquier lectura suelta.

- `MainForm.h`: `AceptaPesoBalanza` (la usan `LeePesoBalanza` y `LeePesoBalanzaSystel`). Con
  `balanza-lecturas = N` en `[hardware]` el peso solo se toma cuando llegan N lecturas iguales seguidas;
  mientras tanto queda en 0 ("No se registra Peso"). Default 1 = como siempre.
- `MainForm.h` (`GuardaTramaBalanza`) + `Balanza.cpp` (`pesar_plu`): traza `BALANZA - peso=..., lecturas=...,
  trama=[...]` con lo ultimo que mando la balanza (los no imprimibles como `<xx>`), para confirmar la causa
  la proxima vez.
- `OPC.CPP`, `VARIAB.CPP`, `OPC.H`: clave `balanza-lecturas` y buffer `UltTramaBal`.

### Pendiente

- Sin compilar ni probar. Para activarlo en una caja: `balanza-lecturas = 2` en `[hardware]` del opc.ini.
  Sirve si la balanza transmite el peso en forma continua (el POS nunca le pide el peso); si solo manda una
  lectura por pesada, con 2 no pesaria nunca: volver a 1.
- Revisar el cable/conector de la balanza de CO05 caja 9. Sospecha principal: en CO05 los gabinetes nuevos no
  tienen puerto COM y algunas balanzas se conectan con un adaptador serie/USB. Hubo otro caso en la misma caja
  el 23/10.

---

## 2026-10-23 - Clover: anular una venta QR con el lote cerrado o con devoluciones previas

CloverECR cambio como revierte las ventas QR (respuesta de Fiserv del 23/10): `POST /anulaciones` sobre una
venta QR ya no hace void, crea una DEVOLUCION por lo disponible (monto - devuelto), aun con el lote cerrado o
con devoluciones parciales previas. La operacion vuelve con `tipoOperacion = "DEVOLUCION"` y la venta queda
`DEVUELTA`. Tarjeta no cambia.

- `TjOnline.cpp` (`AnularTarjetaCloverEcr`): en la opcion Anular, los controles "El lote de la venta ya cerro"
  y "La venta tiene devoluciones" valen solo para tarjeta. Con una venta QR se deja anular y se revierte lo
  disponible (es el importe que ya mostraba la confirmacion).
- Lo demas no depende del cambio: el POS solo mira que la operacion venga APROBADA, graba en el trans el
  mismo registro de anulacion con el importe que informa CloverECR (confirmado: es lo devuelto, nunca 0) y
  no manda nada al webapi de ventas. Al cajero le sale "Se realizo la devolucion", y en el resumen del dia
  esas operaciones suman como devolucion y no como anuladas.

### Pendiente

- Sin compilar ni probar. Las opciones de Clover del menu siguen comentadas (`CORRI.CPP`).

---

## 2026-10-22 - Parking: ticket de estacionamiento cobrado sin avisar a Parking (sin POST)

Caso: caja 24, 21/10 18:42, ticket 83/537-209346, estadia 29051. Se cobro bien pero en `LogParking.txt` no
figura el POST `actualizar-estado`, asi que en Parking la estadia sigue pendiente.

Causa: el cajero toco la tecla de Parking dos veces, la segunda con el ticket ya abierto. `IngIdParking()`
ponia `idParking = 0` en la primera linea, antes de ver si habia un ticket abierto; con ticket abierto sale
por el aviso "no esta habilitada la opcion", pero el id ya estaba borrado y al cerrar `DUMP.CPP` no manda el
POST (exige `idParking > 0`).

- `OperPromosServ.cpp` (`IngIdParking`): `idParking` se limpia recien cuando se va a pedir un id nuevo (antes
  del dialogo `frmIngNumParking`), no al entrar a la funcion.
- Mismo archivo: `idParking` vuelve a 0 si `GetDatosParking` da error de comunicacion, si no encuentra la
  estadia, si viene sin precio o cantidad, o si `plu(0)` no abre el ticket. Antes el id quedaba cargado sin
  item, y un ticket cargado a mano despues hacia el POST a Parking con esa estadia (paso el 21/10 18:31 con
  la 28059 por error de comunicacion; esa vez el cajero volvio a tocar la tecla y no hubo dano).

- Mismo archivo: el precio que manda Parking (`xPrecEcom` / `xsPrecEcom`) se limpia despues del `plu(0)` de la
  estadia. Antes quedaba cargado hasta el fin del ticket y `PLU.CPP` lo aplicaba a todo lo que se fichara
  despues: en un ticket con estacionamiento y otros articulos, esos articulos salian al precio de la
  estadia. Hallado leyendo el codigo; en el log de la caja 24 del 21/10 no hubo tickets mixtos.

### Pendiente

- Sin compilar ni probar.
- La estadia 29051 (ticket 209346, $5000 efectivo) hay que informarla a mano en Parking.

---

## 2026-10-21 - PrismaECR: numero de terminal y estado ERROR

Para el API Gateway de PrismaECR de master (commit 37f0d57), que todavia NO esta desplegado. Funciona con las
dos versiones del Gateway: sin el campo, la terminal queda 0 como hasta ahora.

- `PosPaymentResponse` y `PosAnulacionResponse`: campo `NumeroTerminal` (string, opcional). En la anulacion
  tiene el mismo valor que `NumeroTerminalPrisma`, que se sigue mandando por compatibilidad.
- `frmPrismaECR.h`: la venta aprobada guarda la terminal en `NroTerminal` (antes la linea estaba comentada y
  quedaba "0"). `MPAGO.CPP` ya la grababa en el `PagoDoc` y en el cupon del trans.
- Estado final nuevo `ERROR`: PrismaECR no pudo confirmar el resultado con Payway. `MsgAlertPrismaECR` corta
  la consulta (antes seguia hasta el tiempo excedido y cancelaba la intencion, y el cajero podia cobrar de
  nuevo una venta cobrada). La venta avisa que no se sabe si se cobro y que se verifique antes de volver a
  cobrar; la anulacion avisa lo mismo y no graba nada en el trans.

### Pendiente

- Compilado el 2026-10-21 y probado el numero de terminal: OK. Falta probar el estado `ERROR`.

---

## 2026-10-20 - Cobro con Clover (CloverECR), igual que PrismaECR

### Que es

Clover (Fiserv, terminal Flex) se agrega como otro medio de cobro con tarjeta y QR, al lado de Prisma. Una
caja puede tener las dos. El POS no habla con Clover: habla con la WebAPI propia CloverECR (repo
CloverIntegracion), con el mismo esquema que PrismaECR: crea la operacion (202 con `idOperacion`) y consulta
el estado cada 2 s hasta un estado final.

### Configuracion

- `datgral.ini`, LAYOUT: `ecrclover=si` (como `ecrprisma`).
- `app.config` (uno por sucursal): `<appSettings file="ApiKeyCaja.config">` con `CloverEcrUrl` y,
  opcional, `CloverTimeoutMs`.
- `ApiKeyCaja.config` al lado del ejecutable, distinto en cada caja, con `CloverApiKey` (se genera en el
  backoffice). **No se distribuye con las actualizaciones del POS.** Si falta, la operacion avisa
  "Falta CloverApiKey".
- Log: `LogCloverECR.txt` (rota a `.1` ... `.10` como `LogPrismaECR`). La API key no se loguea.

### Cambios

- `TJOCommon/CloverECR`: `CloverClient.cs` y `Contratos.cs` copiados del cliente `CloverECR.ClientePos` del
  repo CloverIntegracion y adaptados a C# 3 (namespace, log, `Pagar` avisa el `IdOperacion` apenas se
  acepta la venta y `EsperarPago` para volver a consultarla). `MsgAlertCloverECR`: ventana de espera como
  `MsgAlertPrismaECR`; ESC pide cancelar la venta (solo antes de presentar la tarjeta). Referencia nueva a
  `System.Web.Extensions`. `TransCloverECR`: cupon con `IdOperacion`, `ClaveBusq`, medio y billetera.
- Pantalla de pago (`PagoForm.h`): boton "Tarjetas Clover", en la fila siguiente a la de Prisma si la caja
  tiene las dos. `frmCloverECR` es copia de `frmPrismaECR` (tarjetas, cuotas, recargo, promos por medio
  de pago); el codigo de marca es el mismo de la tabla de tarjetas (`CodTarjPrisma`, RQ = QR).
- **Venta sin resultado final** (VERIFICANDO, espera de 10 min vencida o corte de red con la venta ya
  creada): queda pendiente (`Dump::CloverPendiente`) y **no se ofrece cobrarla de nuevo**. Al pulsar
  Agregar se vuelve a consultar; si se aprueba y es del mismo ticket se suma al pago. Si el ticket ya se
  cerro o se cancelo, se avisa que esta aprobada y que hay que devolverla. ERROR = no se sabe si cobro:
  se avisa que se verifique en la conciliacion del backoffice.
- Se manda siempre `ecrTransactionId` (sucursal-caja-ticket-cupon): si el POST queda sin respuesta,
  el cliente busca la venta en las transacciones del dia en lugar de reenviarla.
- `MPAGO.CPP`: recargo financiero y grabacion de los cupones como PrismaECR, con `Integracion = 4` en el
  `PagoDoc` del webapi de ventas, `tipoTerminal = 3` en el cupon del trans y la terminal Fiserv que informa
  CloverECR (`numeroTerminal`; en tarjeta hoy llega null y queda 0). Se guarda tambien el numero de serie del
  Flex (`numeroSerieFlex`). El reproceso de pagos lee `tipoTerminal = 3` como `Integracion = 4`.
- Menu de correcciones (`CORRI.CPP`): "Anula Tarjeta Clover" (lote abierto y sin devoluciones),
  "Devolucion Clover" (parcial o total; total con el lote abierto la hace CloverECR como anulacion),
  "Reimprime Recibo Clover" y "Resumen del dia Clover" (reemplaza al cierre de lotes: Clover cierra el
  lote solo). La venta se busca por lote + cupon + autorizacion en toda la sucursal y se muestra para
  confirmar. La anulacion/devolucion se graba en el trans con el importe revertido y el medio de pago de
  la tarjeta (`frmAnulaCloverECR`: copia de `frmAnulaPrismaECR` con el monto a devolver).

### Pendiente

- Compilado el 2026-10-21. Las opciones de Clover del menu de correcciones estan comentadas en `CORRI.CPP`
  (no aparecen todavia): descomentarlas al habilitar Clover.
- Sin probar en caja. Probar contra CloverECR de desarrollo y el Flex sandbox (sucursal 1,
  caja 1): venta con tarjeta, QR, rechazo, ESC, venta pendiente, anulacion, devolucion parcial y total,
  reimpresion y resumen.
- Avisar al webapi de ventas que `Integracion = 4` es Clover.
- Cashback y anulacion/devolucion de QR hoy los rechaza el sandbox de Clover (pendiente con Fiserv).

---

## 2026-10-17 - Articulos que salian a $0.00 en las cajas mayoristas (PRECIO0, paliativo)

### Problema

En CO05 dos articulos escaneados salieron en el ticket a $0.00 y no se cobraron:

- Caja 7, ticket 98665 (17/10 12:08), material 29663: en el trans `IMP=-0.000` y precio unitario 0. La
  cajera lo cobro aparte en el ticket 98666 (ahi salio a $19177.99).
- Caja 2, ticket 316680 (15/10 22:06), material 11190: `IMP=0`. Se ficho una sola vez: salio sin cobrar.

En los dos casos la caja cuadra (se cobro lo que imprimio la fiscal), pero la mercaderia sale gratis. Es
uno solo por dia en cada caja (1075 y ~3000 registros).

### Lo que tienen en comun

- Tienda mayorista (canal `MA`), lista de precios 2.
- Los dos articulos tienen `PVM=1` y `CF2=3` en el mplu: al fichar, `ReprocTransMayor` (`FACTU.CPP`) vuelve
  a leer el precio y reescribe el trans.
- Se escanearon justo despues de pesables del mismo ticket, que rearman el ticket con el precio mayorista
  de pesables (`mayprecpesable`).

### Causa

**Sin identificar.** Defectos encontrados en el camino que reescribe el precio (`ReprocTransMayor` y
`MostrarMayorEnPantalla`): el `Seek` del articulo no se controlaba ni fijaba el indice (si falla, el `Get`
en EOF devuelve blancos), el precio se leia en el buffer global `msg`, y un precio 0 se grababa igual en el
trans. Descartados: la balanza (no escribe `msg` y toma el lock del lazo principal), scanner, teclado,
timers del form, parking/e-commerce (`xPrecEcom`) y la recarga de promos.

### Cambio (paliativo)

- `ReprocTransMayor` y `MostrarMayorEnPantalla`: precio en buffer local, `Setorder("mplucod")` y `Seek`
  controlado. Si el precio da 0 **no se reescribe el trans** (queda el precio con que se ficho) y se graba
  la traza `PRECIO0 - ReprocTransMayor: ...` / `PRECIO0 - MostrarMayorEnPantalla: ...` con codigo,
  resultado del Seek, campo, texto leido, lista y configuracion mayorista.
- `plu()` (`PLU.CPP`): un articulo NO pesable con precio 0 no se registra; aviso "El articulo NO tiene
  precio, NO se registra" y traza `PRECIO0 - PLU: ...` con la lista usada y el texto leido. El umbral es
  `fabs(precio) < 0.005`: no bloquea los articulos de $0.01 (material 99991) ni cambia los de precio
  negativo.
- **Cambia el comportamiento:** si algun articulo no pesable tiene precio 0 en el mplu a proposito, ya no
  se puede fichar.

### Que mirar en el log

Buscar `PRECIO0`. Si sale `PRECIO0 - ReprocTransMayor` el ticket quedo bien y la traza dice por que se leyo
0 (`seek=0`: no encontro el articulo; `leido` en blanco con `seek=1`: el campo vino vacio o no existe la
columna `campo`). Si sale `PRECIO0 - PLU` el cajero vio el aviso y el articulo no se registro.

---

## 2026-10-15 - deptos-balanza se perdia si la caja tenia no-vende-deptos o no-vende-arts

### Problema

En `datgral.ini`, `deptos-balanza` (departamentos que acepta la balanza) no tenia efecto en las cajas que
ademas tienen `no-vende-deptos` o `no-vende-arts`: la balanza aceptaba cualquier departamento.

### Causa

`GeneraFiltroDepto` (`SRC/Kernel/OPC.CPP`) ponia `deptopesables` en -1 al empezar, en cada llamada, sin
importar que arreglo estuviera cargando. Como `no-vende-deptos` y `no-vende-arts` se leen despues de
`deptos-balanza`, lo borraban. Codigo de antes: afecta a las cajas en produccion con esa combinacion.

### Cambio

- `GeneraFiltroDepto` ya no limpia `deptopesables`: `LoadOpc` inicializa los arreglos al principio.
- Se quita el comentario de `superv-arts` que pedia leerlo antes de `deptos-balanza` (ya no hace falta).
- **Cambia el comportamiento** en las cajas con `deptos-balanza` y `no-vende-deptos`/`no-vende-arts`: a
  partir de esta version la balanza solo acepta los departamentos de `deptos-balanza`. Revisar que esa
  lista este bien en esas cajas antes de instalar.

---

## 2026-10-15 - Articulos que solo se fichan con el supervisor (superv-arts)

### Pedido

El material 99991 ("Diferencia De Caja", $0,01) solo se tiene que poder fichar con la intervencion del
supervisor.

### Cambio

- Clave nueva `superv-arts` en la seccion `[gral]` de `datgral.ini` (no en `opciones.ini`): lista de codigos
  separados por coma, como `no-vende-arts`. **Sin la clave se toma el 99991**; con `superv-arts = 0` no se
  controla ningun articulo.
- `SRC/Functions/PLU.CPP`: `plu_` toma si la caja esta en X1 (supervisor logueado) ANTES del bloque que la
  devuelve a REG, y `ChkArtSuperv` rechaza el articulo de la lista si no lo esta ("Necesito AUTORIZACION
  para fichar el articulo / Llame al supervisor."). Se controla al buscar el articulo y tambien al repetir
  la ultima fichada con la tecla PLU. Como `plu_` desloguea al supervisor, la autorizacion vale para una
  sola fichada. El login/logout del supervisor ya queda en el trans (quien autorizo).
- `SRC/Kernel/OPC.CPP`, `SRC/Functions/VARIAB.CPP`, `SRC/Include/OPC.H`: lectura de la clave y el arreglo
  `supervarts`. La lectura va antes de `deptos-balanza` porque `GeneraFiltroDepto` limpia `deptopesables`
  en cada llamada (defecto previo: `no-vende-deptos` y `no-vende-arts` ya borran `deptos-balanza`; se
  corrige aparte, ver la entrada de arriba).
- Solo en caja: los tickets de la cobradora (preventa por SQL) no pasan por `plu_` y no se controlan.

---

## 2026-10-14 - Arqueo: los registros del trans no traian el codigo del medio de pago

### Problema

En el `trans.dbf`, los renglones del arqueo (func 14 por medio y func 22 con el detalle de billetes o
cupones) no permitian saber de que medio de pago eran sin depender de la descripcion. Lo necesita el
aplicativo de arqueos que imputa en SAP.

### Causa

- Func 14: `MPAG` es la posicion del medio en la lista ordenada del arqueo (`y + 1`), no su codigo.
- Func 22: `MPAG` es la posicion del medio dentro del arreglo `mpagos` (`(mp - mpagos) + 1`), que no
  coincide con la del func 14. En el arqueo resumido el medio no esta en ese arreglo (es un consolidador
  de `mpconso`) y la resta de punteros da un numero negativo sin sentido (-94, -51 en CO21 caja 6).
- Ademas, `DDecla_.nombregrupo` era un solo `char` y el `sprintf` de la descripcion escribia hasta 24
  bytes fuera de la estructura (en el stack); y `FLAG` (control) solo se cargaba en el renglon de TOTALES,
  en los demas quedaba lo que hubiera en memoria.

### Cambio

- `SRC/Include/FUNCS.H`: campo nuevo `nro` en `DDecla_` y `DDeclaDT_`, grabado en la columna `NRO` del
  trans (la misma donde el func 2 graba el medio de pago). `nombregrupo` pasa a `char[30]`.
- `SRC/Functions/CAJERO.CPP`: func 14 y func 22 graban `NRO` = codigo del medio (`mp->nro`); en el arqueo
  resumido es el `LINKECR` del grupo. En TOTALES (`MPAG = 999`) `NRO = 0`. El func 14 graba `FLAG` en
  todos los renglones.
- Func 14: `OTROP` = 1 si el arqueo es resumido (`NRO` es el codigo del grupo, no del medio) y 0 si es
  detallado. Va en el renglon de TOTALES y, como `FLAG`, tambien en los de cada medio.
- `MPAG` queda como estaba, para no romper a quien ya lo lea.

---

## 2026-10-14 - Prisma: el numero de cierre de dbverifone.db no avanzaba

### Problema

En `dbverifone.db` el numero de cierre de lote (`actualcierre.numact`) queda siempre en 1, asi que todas
las transacciones se graban con `nrocierre = 1` y no se puede saber a que cierre de lote pertenece cada
cupon (lo necesita el aplicativo de arqueos).

### Causa

`AccesoDb.WriteCierre` grababa el numero nuevo con
`update actualcierre set numact = N and tipoverifone = 1`: falta el `where`, y SQLite toma
`N and tipoverifone = 1` como una expresion logica que da 1. Probado con una copia de la base.

Hoy no tiene efecto visible: como todas las transacciones tienen `nrocierre = 1`, el cierre las marca a todas
como cerradas y la caja sigue eligiendo bien entre anulacion (lote abierto) y devolucion (lote cerrado).

### Cambio

- `TJOCommon/Prisma/AccesoDb.cs`: `... set numact = N where tipoverifone = 1`. En el primer cierre despues
  de instalarlo se cierran las transacciones con numero 1 (todas las anteriores) y se pasa al 2.

---

## 2026-10-13 - Prisma: una venta aprobada no quedaba en dbverifone.db despues de una anulacion

### Problema

En la prueba del 13/10 (por serie, sin la DLL) se intento anular y despues se hizo una venta: la terminal
la aprobo (cupon 117) y la caja cobro bien, pero `AccesoDb.GuardarTransaccion` fallo con
`database is locked` y la venta NO quedo en `dbverifone.db`. Sin ese registro despues no se puede anular
desde la caja ("No se encontro la operacion indicada").

### Causa

`AccesoDb.GetTransaccion` (lo llama cada anulacion o devolucion para buscar la venta original) abria un
`SQLiteDataReader`, leia una sola fila y nunca lo cerraba. Con la consulta a medio recorrer SQLite mantiene
el bloqueo de lectura de la base hasta que el GC libera el reader, y cualquier escritura de ese lapso
(el INSERT de la venta siguiente, o el UPDATE del estado tras una anulacion aprobada) da
`database is locked`. Reproducido con una copia de la base. Codigo de siempre: tambien afecta a las cajas
en produccion.

### Cambio

- `TJOCommon/Prisma/AccesoDb.cs`: el reader va en `using` en `GetTransaccion`, `GetTarjetas` y
  `GetPlanes` (estos dos recorren hasta el final, pero una excepcion a mitad dejaba el mismo bloqueo).

---

## 2026-10-10 - Newland: operacion opcional por la DLL oficial de Prisma (VpiPc_32.dll)

Prisma pidio probar su DLL de integracion (`VpiPc_32.dll`, "Pos Integrado Interprete", manual v1.17 en
`Docs/`) en lugar del protocolo serie propio, para ver si el NAK con LRC 0x03 tambien aparece con la
integracion oficial. La DLL **no** se da por solucion del LRC 0x03: es para comparar.

### Cambio

- Llave nueva en el `app.config` de la caja: `<add key="ModoNewland" value="dll"/>`. Sin la llave, o con
  cualquier otro valor, todo sigue por el puerto serie exactamente como antes. La vuelta atras es sacar la
  llave, sin recompilar.
- `TJOCommon/Prisma/Vpipc.cs`: wrapper P/Invoke de la DLL (estructuras verificadas contra el manual).
- `TJOCommon/Prisma/ViaDllPrisma.cs` (nuevo): hace cada operacion por la DLL y devuelve las mismas
  respuestas que arma `ProtocoloTrxPrisma` (`RtaVenta`, `RtaQrModo`, `RtaCierre`, ...).
  - VEN/VEC -> `vpiPurchase`/`vpiPurchaseExtraCash`, QRZ -> `vpiGetQRZ`, ANV -> `vpiVoid`,
    DEV -> `vpiRefund`, CIE -> `vpiBatchClose`, TAR/PLA -> `vpiGetIssuer`/`vpiGetPlan`,
    ULT -> `vpiGetLastTrxData`, ULC -> `vpiGetBatchCloseData`, IMT/IMC -> `vpiPrintTicket`/
    `vpiPrintBatchClose`, TES -> `vpiTestConnection` (devuelve 0 = OK si la terminal contesto -> "002", lo que
    esperan los formularios; el manual dice que devuelve 1/2 segun el equipo, pero la DLL 3.1.0.1 no lo hace).
  - Abre y cierra el puerto en cada operacion; una operacion a la vez en todo el proceso (la DLL tiene
    estado global). Si el open falla, cierra y reintenta una vez.
  - Timeout de 90 s para venta, QR, anulacion y devolucion; 120 s para el cierre de lote.
  - Aprobada **solo** con codigo de host `00`, como por serie (11, 85 y la parcial 10 quedan como
    rechazo; decision del 30/09).
  - **linemode = caracter `'1'` (0x31)** (11/11) en venta y devolucion, como la app oficial de Prisma
    (`vpiPCAPP.log`) y el manual de la DLL (`char linemode; Online(1)`). Se mandaba el byte 0x01 del
    protocolo serie (el manual de protocolo v1.1 dice `\x01`): era la UNICA diferencia con el paquete de la
    app. Con 0x01 la venta EL $1.500,05 factura 9999 cerraba con LRC 0x03 y la terminal no daba ACK
    (2 de 2 con la DLL 3.1.0.3); con '1' el LRC se corre en 0x30 (0x33) y no puede dar 0x03 variando
    montos o factura. Prueba 11/11 16:46: EL $1.500,05 con ACK y aprobada (host 00, B14697, cupon 129,
    lote 2). Por serie sigue yendo 0x01.
  - **Sin consulta automatica de la ultima transaccion** (11/11): como por serie, la venta, la anulacion
    y la devolucion van directo a la DLL; si no vuelven con OK queda el error. Entre el 10/10 y el 11/11
    se leia `vpiGetLastTrxData` antes de operar y despues de un error para recuperar una operacion
    aprobada sin respuesta; se saco para que el `vpiPC.log` que se manda a Prisma tenga solo la
    operacion (y sumaba ~4 s por venta). `vpiGetLastTrxData` queda solo para el boton de consulta
    manual de la ultima transaccion.
  - Anulacion y devolucion esperan **180 s** (la venta y el QR siguen en 90): en la prueba del 13/10 la
    terminal pidio la tarjeta y la DLL corto a los 90 s antes de que contestara.
- `OperarTrxPrisma`: los metodos publicos no cambian; cada `Comunicar(comando)` pasa por `Operar()`, que va
  por serie o por la DLL. Cero cambios en el C++.
- `MsgAlertPrisma`: por la DLL la llamada bloquea y no se puede cortar desde la caja, asi que Escape queda
  deshabilitado y el cartel dice "Para cancelar, usar la terminal". Cortar la espera sin cortar la
  operacion dejaria a la terminal aprobando algo que la caja dio por cancelado.
- Log: `LogPrisma.txt` (entrada y salida de cada llamada) + `vpiPC.log` de la DLL (`debug_to_file=1`).

### Para probar en la terminal de prueba

- `VpiPc_32.dll` y `VpiPc.ini` en el directorio de la caja (el ini de `bin/` tiene datos de demo
  "PEPE COMERCIO": revisar antes). La DLL es del 27/05/2025, anterior al manual v1.17.
- A validar: formato de los montos (centavos sin relleno), `linemode` (se manda el byte 0x01, igual que
  por serie), codigo de comercio, fecha de la devolucion y campos del QR.

---

## 2026-10-07 - Vendedor mayorista: el comprobante lo perdia al reprocesar el trans

Revisando el caso de cobradora del mismo dia: el registro del vendedor mayorista (func 40, `DVendMay`) llega
bien al trans de la caja cobradora (`MoveTicket` -> `ToBdSql` -> `Importa.ToDbf` -> `IncorporeTicket`, nadie
lo filtra), pero el numero de vendedor del comprobante (`HeaderDoc.NroVendedor`, que `ClienteComprobante`
graba en `@nrovendedor`) salia **0**.

### Causa

`ProcPlu` carga `docActual->NroVendedor` solo al fichar en vivo (`antNroVend`). Cuando el trans se
reprocesa -ticket recuperado en la cobradora, reinicio de la caja a mitad del ticket, cambio a precio
mayorista- el comprobante se rearma desde el trans y `ProcVendedorMayor(&d, 0)` no hacia nada con el
registro 40. Para el precio mayorista ya habia un parche puntual en `FACTU.CPP` que conservaba el vendedor a
mano; los otros casos no lo tenian.

### Cambio

- `ProcVendedorMayor()` (`VendedorMayor.cpp`), ademas de grabar el registro cuando corresponde, carga
  `Dump::docActual->NroVendedor` con el nro del registro si el comprobante ya existe. El func 40 siempre va
  despues del primer articulo, asi que en el reproceso `docActual` ya esta creado.
- Al fichar en vivo no cambia nada: ahi `docActual` todavia no existe y lo sigue cargando `ProcPlu`.
- El vendedor queda asi en los dos lados: en el trans (registro 40) y en el comprobante.

---

## 2026-10-07 - Cobradora: si el envio fallaba se borraban articulos del ticket y el fiscal salia con uno solo

Caso real: CO21 caja 8, 07/10, cliente 40358920, comprobante fiscal **3259**. Ticket con vendedor mayorista y
20 articulos ($2.535.458,76). Al enviarlo a la caja cobradora fallo `TransSql.Exporta.ToBdSql`
(`El proveedor 'VFPOLEDB.1' no esta registrado en el equipo local`: la caja no tiene el OLE DB de Visual
FoxPro) y se cobro en la misma caja. Los pagos (MercadoPago QR + efectivo) cubrieron los 20 articulos, pero
el fiscal imprimio **solo el primero** ($1.035.840) e informo un vuelto de $1.499.618,76. En el `trans.dbf`
quedo un solo articulo; el ticket completo esta en `resu.tk`.

### Causa

Cuando el envio falla, `EnviarACobradora()` (`MPAGO.CPP`) deshace lo que el propio envio agrego al trans
(factura a consumidor final, promos de cobradora y percepciones). Para eso recorria el ticket desde
`ActualTrans` y borraba **todo a partir del primer** func 8, 26, 28, 31, 38 o 40.

El func 40 (`DVendMay`, vendedor mayorista) no lo agrega el envio: lo graba `ProcPlu` inmediatamente despues
del **primer articulo** fichado tras elegir el vendedor. El borrado empezaba ahi y se llevaba el resto de los
articulos. La pantalla y `xTotal` conservaban los 20 items, por eso se cobro el total correcto, pero el
fiscal se arma desde el trans.

La rama `WFACT` (y su `!SendToFact`) tenia el mismo criterio con 8, 26 y 28: borraba de mas si alguno de
esos func aparecia antes en el ticket.

### Cambio

- `EnviarACobradora()` guarda `tDbf.RecCount()` **antes** de grabar nada (antes del `DFactu1`).
- Nueva `DescartaEnvioCobradora()`: si el envio falla, borra solo los registros posteriores a esa marca,
  que son exactamente los que agrego el envio, y hace `Pack()` + `LimpiarNoAnulables()` como antes.
- Se usa en los tres lugares: `catch` de `FACTSQL`, `!SendToFact` y `catch` de `WFACT`.

### Pendiente

- Regularizar el comprobante 3259 de CO21/8 (19 articulos sin facturar, vuelto informado que no se
  entrego): lo resuelve contabilidad.
- Instalar `VFPOLEDB` en CO21 caja 8 (y revisar las otras cajas de la tienda).

---

## 2026-10-01 - Promos: dos recargas simultaneas duplicaban promos y el descuento simulado salia doble

Caso real: CO06 caja 7, 30/09, ticket **164903**. La promo 250 (`20260924000051`, "Promo 20%des Yogur LS")
simulo su descuento **dos veces en la misma pasada** (traza `PROMOSIM`, pasadas 87 a 89, misma accion 1, sin
el aviso de promo repetida): la pantalla de pagos pidio 10.833,32 y la fiscal esperaba 11.224,42 (un solo
descuento de 391,10). Se cobro con MercadoPago el importe de menos, la caja quedo trabada y la venta se anulo.

Es el mismo problema de CO27 caja 7 (18/09) y caja 1 (17/09, tickets 183744 y 183745), que habia quedado
sin causa raiz.

### Causa

La lista `promos` se recargaba desde **dos hilos a la vez**:

- `ResetPOSAcumInternal()` (`DUMP.CPP`) pone `inOper = 0` al cerrar el ticket, y recien despues
  `ResetPOSAcum()` llama a `ReloadPromos()` si `forceReloadPromos` esta prendido.
- Si el comando 15 (`RecibePromos()`, `SYNC.CPP`) llegaba en esa ventana, el hilo de sincronizacion veia
  `inOper == 0` y tambien llamaba a `ReloadPromos()`.

`promos` y `Dump::lascanastas` no son thread-safe: los dos `Clear()` y las dos cargas se pisaban y algunas
promos quedaban **en dos `PromoDef` distintos**. `CalcularPromosAntesMP()` las simulaba a las dos; el sello
de pasada de `fbcc1e7` es por objeto y no lo detectaba. La fase real grababa un solo descuento
(`PromoTotalmenteAplicada()`). La lista quedaba asi hasta la recarga siguiente o un reinicio.

Pruebas en los logs:

- **CO27, 18/09 13:28** (`log7.pos`): "Cambio el nombre del promo.new" y "canastas.new" aparecen **dos
  veces cada uno, intercalados**, cosa imposible con un solo hilo. El ticket malo es posterior.
- **CO06, 30/09**: el 164903 es el primer ticket despues de la recarga de las 17:52 y es la unica
  repeticion del dia (3 de 96 pasadas). Tras el reinicio de las 17:57, con el **mismo** `promo.ini`, la
  promo simula una sola vez.
- **Caja 1, 17/09**: la promo 107 salio bien antes de la recarga de las 20:16 y doble despues; los tickets
  buenos de esa ventana usaron otras promos.

### Cambios

1. `SYNC.CPP`, `RecibePromos()`: la recarga inmediata toma **sin esperar** (`WaitOne(0)`) el mismo lock
   que `mpago()`, `subtot()` y `plu()` (`GCStatic::PosProc`). Si lo obtiene y `inOper == 0`, recarga como
   antes. Si esta tomado, la caja esta operando o cerrando un ticket: no recarga y deja
   `forceReloadPromos = true`, y el hilo principal recarga **una sola vez** al cerrar el ticket. Se loguea
   "RecibePromos - Caja operando: las promociones se recargan al cerrar el ticket".
2. `PROMOS.cpp`, `ReloadPromos()`: red de seguridad, una seccion del `promo.ini` no se agrega dos veces a
   la lista; si pasara, se loguea `PROMOSIM - RELOAD: la promo N ya estaba en la lista`.

La recarga en caliente se mantiene (las promociones cambian durante el dia): se hace con la caja libre o al
cerrar el ticket, nunca desde los dos hilos a la vez. Si el comando 15 llega con la caja libre pero el lock
tomado (por ejemplo una consulta de precio), las promos nuevas entran al cerrar el ticket siguiente.

---

## 2026-09-24 - HU03: la NC de un ticket comun del mayorista salia NC A (112) en vez de 110

Caso real: CO05 caja 3, 23/09. Ticket comun **114091** (83) del cliente mayorista (reparticion 17,
condicion RI); la NC "Por solicitud de Factura" salio **NC A 0001-00000001 (112)** con razon social y
CUIT, cuando correspondia la NC comun (110).

### Causa

`IncorporeTicketNC()` (`DUMP.CPP`) arma la NC copiando el ticket original con `InsertFrom`, y el
registro del cliente (9999) pasa de `func=2` a `func=37` **conservando `OTROP=83`** en el DBF. Pero la
tabla `xxDDNcPago` no tenia la entrada `otrop` (en el HU03 se agrego solo a `xxDDmpag`), asi que
`trDecode` no la leia, y `ProcNcMpag()` decidia 112/113 solo por la condicion de IVA.

El mismo olvido afectaba al informe de comprobantes del POS (`CalculateExpandedZeta`): el ticket comun
del mayorista se contaba como **T/F -A-** (y su IVA en el bloque de facturas) y su NC como **NC -A-**.
En el informe del 23/09: `T/F -A- [3] 612361.14 Desde: 1411 al 114091`, que incluye los 250.290,73 del
ticket comun. No afecta el Z fiscal de la impresora.

### Cambios

1. `FUNCS.H`: `int tipoCompElegido` al final de `DDNcPago_` y `{ SZ_INT, 'I', "otrop" }` al final de
   `xxDDNcPago` (29 -> 30 campos). Reusa la columna libre, **no cambia el esquema** del DBF.
2. `MPAGO.CPP`, `ProcNcMpag()`: si el registro trae 83, `TipoComprobante = 110` y `GlobalTF = 0`;
   `PrintEncab()` arma la NC comun sin datos del cliente.
3. `DUMP.CPP`, `CalculateExpandedZeta()`: con 83, la venta cuenta como ticket a C/F y la NC como NC a
   C/F (la fija el `tipoDoc` 110 del cierre).

`FUNCS.H` esta en el PCH: requiere **rebuild completo**. Lo ya emitido (NC A 1 y factura A 1411) no se
corrige con esto.

---

## 2026-09-18 - Newland (Prisma): vuelta al protocolo homologado + protecciones que no tocan el cable

Tras la actualizacion de los Newland, el equipo responde **NAK a toda trama cuyo LRC vale 0x03**
(= `<ETX>`): 15/15 en la caja 7 del 20/09, 0 NAK con cualquier otro LRC. Con tarjeta EL cae 1 de cada
16 ventas. Se destraba cambiando un centavo el monto. Consulta abierta con Prisma.

Un cambio del 09-16 (nunca commiteado) mandaba `sp.Write` en vez de `sp.WriteLine` y reintentaba ante
NAK: no arreglo el LRC 0x03, el equipo paso de contestar NAK a quedarse mudo, y la caja se colgaba
(18/09 12:34). **Se vuelve a `sp.WriteLine` y al corte seco del NAK, como estaba homologado.**

### Se conservan (`OperarTrxPrisma.cs`, ninguna cambia lo que ve el equipo)

1. `ControlarRespuesta()` despues de `Comunicar()` en Test, Venta, ExtraCash, QR, Devol/Anul y Cierre:
   el NAK del paso 3 terminaba "sin error y sin respuesta" y `HacerVenta` tiraba NullReference. Ahora
   sale "EL NEWLAND NO DEVOLVIO RESPUESTA, VERIFICAR LA PANTALLA DEL EQUIPO".
2. `rtaBase = null` al empezar `Comunicar()`, para no tomar la respuesta de la operacion anterior.
3. `InicTmrSend()` al mandar el comando (paso 2): sin timer, si el equipo no contestaba nada la caja
   quedaba colgada para siempre. No limita la espera de la autorizacion (paso 4).
4. `VuelcaLog()`: el log lo escriben el hilo principal y el de `DataReceived`; con `File.AppendText`
   chocaban ("El proceso no puede obtener acceso al archivo 'LogPrisma.txt'") y la excepcion cortaba
   el cobro. Ahora `lock` + `FileShare.ReadWrite` + `try/catch` vacio.

Compilado el 18/09, en las cajas desde el 19/09.

---

## 2026-09-18 - Promos: una promo del promo.ini se simula una sola vez por pasada

Continuacion de la entrada de mas abajo del mismo dia. Con dos casos nuevos (caja 1, 17/09, tickets
183744 y 183745) quedo acotado donde ocurre la duplicacion, y aparecio que la reconciliacion de esa
entrada **no cubre este escenario**.

### Los tres casos tienen la misma firma

| ticket | articulos | descuento | cierre fiscal | 1er pago |
|---|---|---|---|---|
| 183744 (caja 1) | 21.707,59 | -346,00 (promo107) | 21.361,59 | 21.015,59 = items - **2** desc |
| 183745 (caja 1) | 43.752,07 | -417,90 (promo123) | 43.334,17 | 42.916,27 = items - **2** desc |
| abierto (CO27/7) | 99.355,28 | -3.709,99 (promo117) | - | 91.935,30 = items - **2** desc |

En los tres hay **un solo** renglon `func=4` y un solo `Para aplicar importe descto` en el log: el
descuento real se aplica bien una vez, el que se duplica es el simulado con el que se arma la pantalla
de medios de pago. El cajero cobra de menos y al POS le queda pendiente justo el descuento.

Son promos distintas y ninguna esta repetida en `promo.ini` (caja 1: 280 secciones, ninguna duplicada,
227 activas, una sola seccion activa por cada lista). Ocurre en **2 de 119** tickets con descuento de esa
jornada. Cancelar el TOTAL y volver a apretarlo acompana a los tres casos pero no alcanza como
explicacion: 17 tickets que tambien cancelaron dos o mas veces salieron bien.

### Por que la reconciliacion no alcanzaba

`CalcularPromosAntesMP()` arranca con `ClearDescuento()` y, entre que vuelve y que
`EditaPagoExtendido()` lee `VerPendiente()`, no hay otro codigo que escriba en `descuentos`. Entonces
las dos llamadas a `CommonDescto()` caen **dentro de la misma pasada**, y ahi `simDesctoAcum` tambien
queda duplicado: las dos cifras coinciden y el control no dispara. Ese control sigue sirviendo para
contaminacion de afuera de la pasada, que es otro caso.

### Cambio

Sello de pasada **por objeto `PromoDef`**. `pasadaSimActual` se incrementa al empezar cada recorrido de
simulacion (`CalcularPromosAntesMP()` y `ApliPromoCobra()`), y cada promo guarda en `pasadaSim` la
ultima en la que se la evaluo. El `for` visita cada `PromoDef` una sola vez por definicion del
recorrido, asi que verla dos veces con el mismo numero de pasada significa que el puntero esta repetido
en `promos` o que la lista cambio durante el recorrido -- `ReloadPromos()` tambien corre desde el hilo
de sincronizacion (`SYNC.CPP:530`, con un `if (inOper == 0)` sin lock. En cualquiera de los dos casos
saltear la segunda visita es lo correcto, y queda la traza
`PROMOSIM - PROMO REPETIDA EN LA PASADA`.

A diferencia de un guard por accion, esto **no** rompe a las acciones que llaman varias veces a
`CommonDescto()` dentro de una misma accion (`F_DescTotalIva2`, `F_TraeStockPremio`), y a diferencia de
un flag por ticket no puede convertir un duplicado en un descuento faltante.

### Alcance

El control vale **solo para las promos que salen del `promo.ini` / `canastas.dbf` locales**, que son las
que carga `ReloadPromos()` y que ahora quedan marcadas con `PromoDef::desdeIni`. Quedan fuera:

- Las promos "fiel" que trae `CargaPromosExtra()` desde el servidor: se marcan `desdeIni = false` y no
  entran en el control.
- Todo el camino de Janis (ecommerce): `mpago_()` llama a `CalcularPromoJanisAntesMP()` **en lugar de**
  `CalcularPromosAntesMP()`, y ni esa funcion ni `AplicaPromoJanis()` recorren `promos` ni pasan por
  `CommonDescto()`, asi que no los toca nada de esto.

### Pendiente

Sigue sin identificarse **como** llega la promo a evaluarse dos veces en la misma pasada. El sello lo
impide y lo deja en el log; recien con esa traza de produccion se va a poder cerrar la causa.

---

## 2026-09-18 - Promos: el descuento SIMULADO se contaba dos veces y no dejaba traza

### Contexto

En CO27, caja 7, el ticket abierto del 18/09 (`trans-bak.dbf`) sumó $99.355,28 de artículos y tenía
una sola promo con descuento, la 117 (`codpromo 20260917000007`, 35 % sobre dos unidades del PLU 25584):
**-$3.709,99**. El total correcto era $95.645,29, pero la pantalla de medios de pago mostró
**$91.935,30**, que es $99.355,28 menos **dos** veces el mismo descuento. El cajero cobró esa cifra con
dos cupones Prisma (91.900,00 + 35,30) y al POS le siguió faltando $3.709,99.

Los renglones de pago lo confirman: con `U_PEND = T` el campo `vuelto` guarda el **pendiente**, y quedó
en $3.745,29 tras el primer cupon (91.900 + 3.745,29 = 95.645,29) y en $3.709,99 tras el segundo.

O sea: el descuento **real** se aplicó una sola vez y bien -- hay un único `func=4` de -$3.709,99 y un
único `func=26` con `tpremio=3` --, porque la fase de aplicación tiene el control por promo y por
acción de agosto (`PromoTotalmenteAplicada`, ver CHANGELOG 2026-08-06 y 2026-08-13). El que se duplicó
fue el descuento **simulado** de la fase previa. No hubo reinicio de caja: `log7.pos` tiene una sola
corrida entre las 13:40 y las 13:46, así que no es el bug de doble descuento por reinicio.

La fase de simulación (`CalcularPromosAntesMP`) no tiene ningún control por promo: acumula sobre
`xTotal.AddDescuento()` y su única red es el `ClearDescuento()` de su primera línea más el flag
`promosCalc`, que `mpago_()` pone en `false` en cada tecla mientras no estén aplicadas. Y además **no
loguea nada**: la línea `Para aplicar importe descto` existe sólo en la rama real de `CommonDescto()`,
así que un descuento simulado de más es invisible hasta que el cajero reclama.

### Cambios

1. **`Plugin.cpp`, `CommonDescto()` rama `simular`:** cada descuento simulado deja una línea
   `PROMOSIM - simula descuento: promo N (cod C) accion S, plu P, $X, acum $Y, descuentos $Z`. Con eso,
   dos veces la misma promo (o la misma acción) en una pasada se ve de una leída.

2. **`PROMOS.cpp`, `CalcularPromosAntesMP()`:** el recorrido acumula aparte en `simDesctoAcum` lo que
   va sumando, y al terminar contrasta ese valor contra `xTotal`. Si no coinciden, lo deja en el log
   (`PROMOSIM - DESCUADRE`) y **corrige el acumulador** al importe que calculó esta pasada. También
   traza el descuento con el que entró (debería ser siempre 0) y el pendiente con el que sale, que es
   justo el número que `EditaPagoExtendido()` le pasa a la pantalla de pagos.

   El invariante es sólido porque la pasada es un recálculo completo que arranca de cero y **el único
   código que escribe en `descuentos` durante ella es ese `CommonDescto()`** (`PluginFuncs.cpp` no está
   en `POS.VCPROJ`; el de la rama Janis es otra función). Entonces la corrección nunca puede borrar un
   descuento legítimo: sólo saca lo que esta pasada no puso.

   No se usó un guard por promo ni por acción a propósito: una sola acción puede llamar varias veces a
   `CommonDescto()` (`F_DescTotalIva2`, `F_TraeStockPremio`), y un flag por ticket ya se descartó en
   julio porque cambia duplicar por faltante.

   `ApliPromoCobra()` abre su propio recorrido de simulación, así que también resetea el acumulador.

3. **`Total.h`, `tagTotal::Clear()`:** ahora también resetea `descuentos`. Reseteaba `venta`, `pagos`,
   `recargos`, `recfinan` y `descMedioPago` pero no ese, y lo único que lo limpiaba eran las funciones
   de `PROMOS.cpp`. Un ticket que terminara por un camino que no pasa por ellas dejaba el importe vivo,
   y el subtotal en pantalla del ticket siguiente salía de menos hasta que se apretara TOTAL. Se agregó
   `VerDescuentoDouble()` para poder contrastarlo.

### Pendiente

El mecanismo exacto por el que la simulación sumó dos veces **no está identificado**: con `trans-bak.dbf`
y `log7.pos` se prueba el importe duplicado, pero la fase 1 no dejaba rastro. La traza nueva es
precisamente para cerrarlo en la próxima ocurrencia. Sospecha principal a verificar: `CargaPromosExtra()`
agrega a `promos` **sin** hacer `promos->Clear()` (la línea está comentada), así que una promo "fiel"
cargada dos veces quedaría duplicada en la lista; la fase 1 la simularía dos veces y la fase 2 la
aplicaría una sola, porque `BuscaPromoAplicada()` indexa por `codPromo`. Encaja con que el problema sea
aleatorio y con promos distintas.

---

## 2026-09-17 - Vouchers: la pila de pendientes se llenaba en 9 y descartaba el resto en silencio

### Contexto

En CO21, caja 6, el ticket 6302 del 17/09 (cliente mayorista, repartición 17) tenía que emitir 27
vouchers 171 y salió con 8. La promo había calculado bien: el premio en el `trans` de ese ticket
(`func = 26`, `codpromo = 20260914000001`) trae `p1 = 171` y `p2 = 27`.

El límite estaba en la impresión. `StackVoucher()` cortaba con `voucherPendCount == 9` sobre un
arreglo de 10, así que un ticket nunca podía dejar más de 9 vouchers pendientes. El ticket 6302 apiló
primero un voucher 164 y después los 27 del 171: entraron el 164 y 8 del 171, y las 19 llamadas
restantes volvieron sin hacer nada **y sin dejar traza**, por eso el log no mostraba ningún error.

`F_VoucherC` (`VOUCHERC(nro, cant)`) llama a `StackVoucher()` una vez por copia, de modo que cualquier
promo cuya cantidad dependa del monto de la venta puede pasarse del tope.

### Cambios

`VOUCHER.CPP`:

1. El tope pasa a ser `MAX_VOUCHERS_PEND`, definido en 100, y el arreglo `vouchersPend` se dimensiona
   con esa constante. La guarda ahora compara `>= MAX_VOUCHERS_PEND`, así que se usan los 100 lugares
   (antes el arreglo tenía 10 y solo se llenaban 9).
2. El descarte por pila llena deja una línea en el log:
   `AVISO - voucher <nro> descartado: pila de pendientes llena (100)`.

El `nro` inválido (fuera de 0..999) sigue saliendo en silencio, como antes.

### Pendiente

Los vouchers de promo se expanden al apilarse, con el comprobante fiscal todavía sin abrir, así que
`@TICK_NRO@` sale con el número del ticket anterior (en el log del 17/09, los del 6302 dicen
`Ticket: 6301`). Es el mismo defecto que se corrigió en `0fa41b0` para `@TICKET@` en la ruta de
`mpago_()`, pero la ruta de promos no se tocó.

---

## 2026-09-17 - Trans: renglón con `func` dañado y borrado por un buffer compartido entre hilos

### Contexto

En el `trans` de CO04, caja 2, del 14/09, el registro 806 (un artículo pesable ya facturado por la
impresora) quedó con `func = "  D"` en lugar de `"  4"` y marcado como borrado. El resto del registro
estaba intacto.

- El borrado es consecuencia: `trDecode` borra todo renglón cuyo `func` no reconoce, y por ahí pasan
  la Z, el arqueo del cajero y las ventas rápidas. Esos recorridos saltean los borrados, así que el
  artículo deja de sumar en los informes del POS.
- La `D` sale de una condición de carrera sobre `tdes_`, un buffer global. `trEncode` arma ahí el
  valor de `func` (`"4"`) y lo pasa a `Replace`. En paralelo, `xCopyFile` (hilo de sincronización con
  el server, sin el lock del trans) hace `sprintf(tdes_, "DBGCopyFile: ...")`, porque `POSDEBUG` está
  definido en el build. Si el `sprintf` alcanzó a escribir solo la `D`, `tdes_` queda `"D"` y
  `Replace` lo alinea a la derecha: `"  D"`.

### Cambios

1. `SYNC.CPP`, `xCopyFile` y `xCopyDosFile`: los mensajes de depuración usan un buffer local.
2. `DUMP.CPP`, `trEncode` y `trDecode`: usan buffers locales en lugar de `tdes_`, así ningún otro
   código que escriba en `tdes_` puede alterar lo que se graba o se lee del trans. De paso, el mensaje
   de error del `Replace` fallido ya no usa el mismo buffer como origen y destino del `sprintf`.

### A tener en cuenta

- Sin compilar ni probar en caja.
- Diagnóstico por el contenido del registro y el código: el log no registra la copia que coincidió.
- Queda un riesgo del mismo tipo sin tocar: `pbuff` (`IDX.CPP`) es global para todos los `Replace` e
  índices, y el hilo de sincronización hace `Replace` sobre `comandos.dbf` sin el lock del trans.

---

## 2026-09-15 - Seq: la fecha del comprobante sale del renglón al reprocesar

### Contexto

El `Seq` se calcula con el día del comprobante (`HeaderDoc.FechaHora`). Esa fecha la ponía
`ProcPlu` con la hora actual **también al reprocesar**: un ticket de las 23:59 que se vuelve a
cerrar después de medianoche (por ejemplo tras un reinicio) cambiaba de día y generaba otro `Seq`.
Además, `LeeCCDatos` la pisaba con la hora de elección del cliente, que un reproceso no repite.
Caso marcado por la sesión del webapi de ventas.

### Cambios

1. `PLU.CPP`, `ProcPlu`: al reprocesar (`fwrite = 0`), `FechaHora` del comprobante y `Hora` de la
   línea salen de `fecha` (AAAAMMDD) y `hora` (HHMMSS) del renglón. En vivo sigue la hora actual.
2. `MPAGO.CPP`, `LeeCCDatos`: carga `FechaHora` solo si todavía no tiene valor.

### A tener en cuenta

- Sin compilar ni probar en caja.
- `Hora` de las líneas reprocesadas ahora lleva también la fecha del renglón (antes, el día del
  reproceso).

---

## 2026-09-15 - Seq y reintentos: ajustes tras contrastar con la base del webapi

### Contexto

La sesión del webapi de ventas contrastó los cambios con la base productiva y marcó dos riesgos:

- **Clave del `Seq`**: incluía el total y la cantidad de líneas. Al reprocesar el ticket, las
  líneas anuladas no se vuelven a cargar (en vivo sí quedan en `Detalle`, marcadas), así que un
  segundo cierre de un ticket con correcciones cambiaba la cantidad y generaba otro `Seq`: el
  índice único del webapi no lo frenaba.
- **Descarte por intentos**: un ticket con timeout o error 5xx pasaba a `ERROR_PERMANENTE` a los
  10 intentos (unos 90 minutos). Con la base del webapi caída o bloqueada ese rato, quedaba para
  gestión manual. El webapi responde 500 solo ante errores transitorios.

### Cambios (`LibEntidades/Alberdi`)

1. `SeqComprobante`: la clave es tienda, caja, punto de venta, tipo, número y día, que identifican
   el comprobante fiscal.
2. `Ticketsyncrepository.MarcarError`: el ticket sigue `PENDIENTE` sin importar cuántos intentos
   lleve (a partir del sexto, cada 15 minutos). `ERROR_PERMANENTE` queda solo para lo que el
   servidor rechaza (4xx, `MarcarErrorPermanente`). Se quita `MAX_INTENTOS`.
3. `Syncworker`: al llegar a 10 intentos deja un aviso en el log y en
   `TicketsNoSincronizados.txt`, una sola vez, y sigue reintentando.

### A tener en cuenta

- Compilado con MSBuild 3.5 y probado aparte (`Seq` y reintentos contra SQLite). Sin probar en caja.
- Dos comprobantes distintos con el mismo número el mismo día, en la misma caja y punto de venta,
  tendrían el mismo `Seq`: solo pasaría si el impresor fiscal repite número.
- Un ticket que el webapi no pueda grabar nunca por un error transitorio se reintenta cada 15
  minutos indefinidamente; el aviso en `TicketsNoSincronizados.txt` lo deja a la vista.

---

## 2026-09-15 - SyncWorker: espera creciente entre reintentos de un ticket

### Contexto

- Un ticket que fallaba por timeout o error del servidor se reintentaba en el ciclo siguiente
  (30 s), sin importar cuántas veces hubiera fallado. Un webapi lento recibía el mismo
  comprobante cada 30 s mientras seguía grabando el anterior.
- Un error de conexión (webapi caído) contaba como intento del ticket más antiguo. Con el webapi
  caído unos 20 minutos (10 ciclos de 120 s) ese ticket pasaba a `ERROR_PERMANENTE` y no se
  enviaba nunca más, aunque el servidor nunca lo había recibido.

### Cambios (`LibEntidades/Alberdi`)

1. `Ticketsyncrepository.cs`: columna nueva `proximo_intento` en `ticket_sync`. Las bases
   existentes se migran solas al abrirlas (`ALTER TABLE` si falta).
2. `MarcarError` programa el próximo intento según los intentos acumulados (`EsperaReintento`):
   30 s, 1 min, 2 min, 5 min, 10 min y después 15 min. Con `MAX_INTENTOS = 10`, el ticket se
   reintenta durante una hora y media antes de pasar a `ERROR_PERMANENTE`.
3. `ObtenerPendientes` saltea los tickets cuya espera no venció; los demás siguen saliendo en
   orden.
4. `Syncworker.cs`: el error de conexión ya no suma intentos al ticket; solo se loguea y corta
   el ciclo, que espera `INTERVALO_BACKOFF` (120 s). El log de cada fallo indica en cuántos
   segundos es el próximo intento.

### A tener en cuenta

- Compilado con MSBuild 3.5 y probado aparte contra SQLite (12 casos, incluida la migración de
  una base vieja). Sin probar en caja.
- El timeout del POST sigue en 15 s.

---

## 2026-09-15 - Total 0 en el comprobante del webapi y tickets enviados a la cobradora

### Contexto

Alrededor del 1 % de los comprobantes llega al webapi de ventas con `Total = 0` y líneas. El total
sale de `tVtaReal`, que se carga recién al empezar a cobrar (`mpago_`). Pasaba en tres casos:

- **Cierres como anulado** (`hasarEop`): anulación total del ticket, ticket enviado a la caja
  cobradora y ticket devuelto por la cobradora. Si no se había empezado a cobrar, `Total = 0`.
- Los **enviados a la cobradora y los devueltos** además se mandaban como `Anulado = true` con sus
  líneas, y después la cobradora manda el comprobante real con las mismas líneas.
- **Reinicio a mitad del cobro en una caja mayorista**: `MostrarMayorEnPantalla` llama a
  `ResetPOSAcumInternal` (`tVtaReal = 0`) y el reproceso de los pagos no lo volvía a cargar.

### Cambios

1. `DUMP.CPP`, `WriteEOPFiscal`: en los anulados el `Total` es el monto anulado
   (`xTotal.VerTotal()`, el mismo que queda en `montoAnul`).
2. `DUMP.CPP`, `WriteEOPFiscal`: el ticket enviado a la cobradora (`pasadoACobradora`) o devuelto
   (`ticketDevuelto`, nuevo en `VARIAB.CPP` / `OPC.H`, lo marca `recupera_sql` en `SUSPEND.CPP`)
   no se graba en el buffer del webapi. `ResetPOSAcum` limpia la marca.
3. `MPAGO.CPP`, `ProcMpag`: al reprocesar el primer pago, si `tVtaReal` está en 0 se carga con el
   pendiente del ticket, como hace `mpago_`.
4. `LibEntidades`, `SeqComprobante`: los anulados conservan el `Guid` aleatorio. La anulación no se
   reprocesa, y un ticket cancelado puede repetir número, día, total y líneas.

### A tener en cuenta

- El C++ sin compilar; `LibEntidades` compilado con MSBuild 3.5 y probado aparte. Sin probar en caja.
- Una anulación real de un ticket recuperado desde la cobradora (`DoCorriAll`) se sigue mandando
  como anulado.

---

## 2026-09-15 - Seq del comprobante derivado de sus datos

### Contexto

El `Seq` que identifica el comprobante ante el webapi de ventas era un `Guid` aleatorio creado junto
con el `HeaderDoc`. En `WriteEOPFiscal` el comprobante se graba en el buffer (`PostComprobante`)
**antes** de avanzar `act_trans`, y en el medio está el POST sincrónico de parking. Si la caja se
cae en ese intervalo, al reiniciar se reprocesa el trans, el ticket se vuelve a cerrar con un
`HeaderDoc` nuevo y viajaba con **otro** `Seq`: ni el `INSERT OR IGNORE` del buffer ni el índice
único del webapi lo frenaban.

### Cambios (`LibEntidades`)

1. `Alberdi/SeqComprobante.cs` (nuevo): UUID versión 5 (RFC 4122) a partir de tienda, caja, punto
   de venta, tipo, número, fecha (día), anulado, total y cantidad de líneas. Sigue siendo un GUID
   de 36 caracteres: el contrato con el webapi no cambia.
2. `ClienteComprobante.PostComprobante`: usa ese `Seq` antes de grabar en el buffer. Si el
   comprobante no tiene número o punto de venta, conserva el `Guid` aleatorio.

### A tener en cuenta

- Compilado con MSBuild 3.5 y probado con un programa aparte (vector conocido del RFC + 13 casos).
  Sin probar en caja.
- Dos comprobantes distintos solo coinciden si repiten todos esos datos. El caso realista son dos
  anulaciones del mismo número, el mismo día, con el mismo total y la misma cantidad de líneas: la
  segunda se daría por sincronizada.
- No lo frena si el reinicio cae otro día o si el impresor asigna otro número al volver a cerrar
  (ahí es un segundo comprobante fiscal, otro problema).

---

## 2026-09-15 - Pagos que no llegaban al comprobante del webapi

### Contexto

Alrededor del 1,5 % de los comprobantes llega al webapi de ventas (AcumVentas) con `Pagos[]` vacío.
El `PagoDoc` se agrega solo en vivo, desde quien llama a `ProcMpag`: `mpago_` para los medios
comunes y el pago extendido para los cupones de Posnet, Prisma y Prisma ECR. Había dos huecos:

- **Reproceso del trans** (reinicio de la caja a mitad del cobro, ticket incorporado): `ProcMpag`
  con `fwrite = 0` no agregaba nada. Como el comprobante se rearma desde cero, los pagos hechos
  antes del reinicio se perdían.
- **SmartPoint (Mercado Pago)**: `mpago_3` nunca agregaba el `PagoDoc`.

### Cambios (`MPAGO.CPP`)

1. `ProcMpag` con `fwrite = 0` agrega el pago desde el renglón (`AgregarPagoDocDesdeRenglon`), antes
   del cierre del ticket. Carga medio, importe, vuelto, hora y extracción. Para los cupones
   integrados (`esposnet`) rearma los datos de la tarjeta que quedaron partidos en los campos del
   renglón: código, cuotas, lote, autorización, cupón, terminal, QR e integración. Si no se pueden
   leer, quedan en su valor por defecto. El registro del cliente (`nro 9999`) no es un pago y no se
   agrega.
2. `mpago_3` agrega el `PagoDoc` de SmartPoint (importe, tarjeta, cuotas, autorización, QR,
   `Integracion = 3`). Al reprocesar, un cupón integrado sin los datos de `mpago_2` también se
   toma como SmartPoint (`Integracion = 3`).

### A tener en cuenta

- Sin compilar ni probar en caja.
- En vivo no cambia nada para los demás medios: los `PagoDoc` de `mpago_` y del pago extendido
  siguen igual, y `ProcMpag` con `fwrite = 1` no agrega nada (no hay duplicados).
- Los datos de tarjeta rearmados del renglón son los que entraron en los campos: si falta alguno,
  el pago llega igual con medio e importe.

---

## 2026-09-15 - Precio mayorista: ítems repetidos en el comprobante del webapi

### Contexto

El webapi de ventas (AcumVentas) recibe comprobantes con líneas idénticas repetidas en `Detalle[]`
(mismo código, importe, cantidad y hora). Pasa solo en las tiendas con precio mayorista
(`modo-mayor` distinto de 0 en `[suspender]` de `opciones.ini`), en más de la mitad de sus tickets.

Causa: `ProcPlu` (`PLU.CPP`) grababa el renglón, llamaba a `ReprocTransMayor` y **después** agregaba
el ítem a `Dump::docActual`. Cuando `ReprocTransMayor` recalcula el precio mayorista (con artículos
con `pvm`, casi en cada escaneo), llama a `ResetPOSAcumInternal` (`docActual = nullptr`) y reprocesa
todo `trans.dbf`, que ya incluye el renglón recién grabado: el comprobante se rearmaba con el ítem y,
al volver, `ProcPlu` lo agregaba otra vez.

Efectos colaterales del mismo rearmado: todas las líneas quedaban con la hora del último reproceso y
se perdía `NroVendedor`.

### Cambios

`PLU.CPP`, `ProcPlu`:

1. El control de montos (`ReprocTransMayor`) pasa a después de cargar el ítem en `docActual`. Si hay
   recálculo, el comprobante se descarta y se rearma desde el trans con el ítem una sola vez (y con el
   precio ya corregido); si no lo hay, queda el recién agregado. No se deduplica nada.
2. Al reprocesar (`fwrite = 0`), `Hora` sale de la hora grabada en el renglón (`hora`, HHMMSS), igual
   que las promociones.

`FACTU.CPP`, `ReprocTransMayor`:

3. Conserva `NroVendedor` del comprobante a través del rearmado.

### A tener en cuenta

- Sin compilar ni probar en caja.
- Los comprobantes ya enviados con líneas repetidas no se corrigen desde el POS.
- `ProcNcPlu` no cambia: no llama a `ReprocTransMayor`.

---

## 2026-09-14 - SyncWorker: limpieza del buffer y 409 como sincronizado

### Contexto

- `TicketSyncRepository.LimpiarSincronizados()` existía pero no se llamaba desde ningún lado:
  `ticketsync.db` crecía sin límite.
- Volvieron a aparecer comprobantes duplicados en el webapi. La solución de fondo es un índice
  único por `seq` del lado del webapi, respondiendo **409** si el comprobante ya existe. Pero el
  `SyncWorker` trataba todo 4xx como `ERROR_PERMANENTE` y lo anotaba en
  `TicketsNoSincronizados.txt`: con el índice, cada reintento tras un timeout quedaba como error.

### Cambios (`LibEntidades/Alberdi/Syncworker.cs`)

1. `LimpiarSiCorresponde()`: en el primer ciclo y después una vez por día borra los
   `SINCRONIZADO` con más de `DIAS_CONSERVAR_SINCRONIZADOS` (30) días. Los `PENDIENTE` y
   `ERROR_PERMANENTE` no se tocan. Si falla, se loguea y se reintenta al día siguiente; nunca
   frena la sincronización.
2. `EnviarAlEndpoint()`: HTTP **409** se da por sincronizado (se loguea). Los demás 4xx siguen
   yendo a `ERROR_PERMANENTE`.

### Pendiente (webapi)

Índice único por `seq` y responder 409 ante duplicado. Mientras el webapi no lo haga, el cambio
2 no tiene efecto.

---

## 2026-09-14 - Promociones: se perdían del comprobante al reprocesar el ticket

### Contexto

`ProcPromo` agregaba la `PromoAplicada` a `Dump::docActual` solo al grabar el renglón
(`fwrite = 1`). El `HeaderDoc` que va al webapi de ventas se rearma desde cero cada vez que se
reprocesa `trans.dbf`, y los ítems (`ProcPlu`) sí se vuelven a cargar, pero las promociones no.
Pasaba en dos casos:

- **Reinicio de la caja a mitad del ticket**, con alguna promo ya aplicada.
- **Precio mayorista** (`PrecioMayor` / `MostrarMayorEnPantalla`, `FACTU.CPP`): llaman a
  `ResetPOSAcumInternal`, que pone `docActual = nullptr`, y reprocesan el ticket. Si ya había
  una promo, se perdía del comprobante aunque la caja no se hubiera reiniciado.

En los dos casos el ticket llegaba al webapi sin promociones. Afecta a la entrada anterior
(`VOUCHERC` informa la cantidad de vouchers).

### Cambios

`PROMOS.cpp`, `ProcPromo`:

1. Agrega la `PromoAplicada` también con `fwrite = 0`, como `ProcPlu` con los ítems. No crea
   `docActual`: los ítems están antes en el ticket y ya lo crearon.
2. Al reprocesar, `Hora` sale de la hora grabada en el renglón (`hora`, HHMMSS) y no de la hora
   del reproceso.
3. El envío a SQL de la cobradora (`#ifdef FACTSQL`) sigue solo con `fwrite`.

### A tener en cuenta

- No hay duplicados: todo reproceso completo parte de `docActual` vacío (`ResetPOSAcumInternal`
  o arranque de la caja). `IncorporeTicket` solo reprocesa los renglones que agrega.
- Los pagos e impuestos del doc no se revisaron con este criterio.

---

## 2026-09-14 - VOUCHERC informa la cantidad de vouchers al webapi de ventas

### Contexto

La promo "Voucher Mayorista UNILEVER" (`codpromo 20260914000001`) usa
`accion = VOUCHERC(171, CNTA)`: imprime un voucher cada $150.000 de la lista 22. Se pidió
mandar al webapi (`/api/ventas/comprobante`) cuántos vouchers se imprimieron.

La `PromoAplicada` ya viajaba en el `HeaderDoc`, pero con `Cantidad = 0`: `F_VoucherC` grababa
un solo renglón `RegisterPrize(1, "171", "", "")`, sin la cantidad, y `ProcPromo` solo miraba
`p2` si `cantpromo` valía `"0.000"`. En un premio 1, `cantpromo` queda vacío.

### Cambios

1. `Plugin.cpp`, `F_VoucherC`: graba la cantidad de vouchers en `p2`. Queda también en
   `trans.dbf` (columna `barrio`) y en `MDPromo.P2` de la cobradora.
2. `PROMOS.cpp`, `ProcPromo`: `Cantidad` sale de `p2` cuando `cantpromo` es `"0.000"` **o está
   vacío**. El resto de los premios 1 y 2 graba `p2` vacío y sigue mandando 0; los premios 3
   usan `cantpromo`, sin cambios.

De paso, la acción `VOUCHER` (un solo voucher, pasa por `F_VoucherC`) manda `Cantidad = 1`.

### Limitaciones

- Se cuentan los vouchers apilados, no los efectivamente impresos.
- Preexistente: `ProcPromo` solo agrega la `PromoAplicada` al grabar el renglón, no al
  reprocesar `trans.dbf`. Si la caja se reinicia con la promo ya aplicada y antes del cierre,
  el webapi no recibe las promociones de ese ticket.
- Falta confirmar que el webapi guarde `Cantidad` de las promociones.

---

## 2026-09-14 - Voucher: la @ del email no se imprimía

### Contexto

El voucher 170 con los datos del cliente (entrada del 2026-09-11) imprimía el email sin la
arroba: `juan@gmail.com` salía `juangmail.com`. No era el motor de vouchers: `ExpandVoucher`
copia el valor de la variable tal cual. Lo borraba el driver de la Hasar PR250
(`prnprot = hasarPR250`): `PrinterPR250::ChkDesP` toma toda `@` o `&` seguida de algo como un
código de modo de impresión (`&4` = doble ancho), la descarta y solo reconoce el `4`.

### Cambios

1. `PrinterPr250.h` / `PPR250.cpp`: `ChkDesP` recibe `bool arrobaLiteral = false`. En `true` no
   interpreta `@` ni `&` y los deja pasar como texto. Los demás llamados (ítems, encabezados,
   pies) no cambian.
2. `PPR250.cpp`, `PrintVoucher`: llama a `ChkDesP(aux, NULL, true)`. El `&4`/`@4` al comienzo
   de la línea ya lo quitaba el bucle previo, así que las plantillas con doble ancho siguen
   igual. Efecto de paso: un `&` en un dato del cliente (por ejemplo la razón social) ahora
   también se imprime.

### Limitaciones

- Una `@4` o `&4` dentro del dato (un email `x@4dominio.com`) se sigue tomando como doble ancho.
- Solo la PR250. `PTermica`, `EpsonTM220F` y los drivers viejos tienen el mismo filtro y no se
  tocaron (no están en uso).

---

## 2026-09-11 - Cliente mayorista: el cajero elige la repartición

### Contexto

Un cliente puede tener varias reparticiones (`CLIENTE_REPARTICION`) y `spGetCliente` devuelve una
sola, elegida por ranking: primero la que tiene día en el `Calendario` para hoy, después la de
mayor `SALDOCAJA`. La 17 (Cliente Mayorista) no tiene filas en el calendario y arranca con saldo
0, así que casi siempre perdía: un cliente 9+17 (Mutual Comodín + mayorista) entraba como 9 y no
podía pedir el ticket común del HU03.

Pedido: si el cliente tiene la 17, la caja muestra sus reparticiones y el cajero elige.
Definiciones del usuario (2026-09-11):

- Preseleccionada la 17.
- Sin la 17, todo sigue automático como hasta ahora (`spGetCliente` sin cambios).
- `CODIGO_MAYORISTA` no se muestra.
- La lista respeta el calendario: una repartición con filas en `Calendario` solo se ofrece en
  sus días (`TIPO 'M'` = todos los días); una sin filas (como la 17) se ofrece siempre.

### Cambios

1. **SQL (base productiva, creado el 2026-09-11):** SP nuevo `spGetClienteRepas @pcod, @Fecha`,
   una fila por repartición que se puede ofrecer en la fecha, con las mismas columnas que
   `spGetCliente`. Los SP existentes no se tocaron.
2. `Controles/FuncClientes.cs`: `BuscaReparticionesCliente(cod)` nueva (devuelve `null` si falla).
   El armado de la fila se extrajo a `LeeCliente(rdr)`, que ahora usan `BuscaClientePorCod` y la
   función nueva.
3. `MPAGO.CPP`, `vCCcod()`: después de `spGetCliente` pide la lista; si trae la 17, deja esa fila
   en `Dump::actCliente` y, si hay más de una, la lista en `Dump::repasCliente` (nuevo, en
   `StaticDump.h`). Sin la 17, o si la consulta falla, no cambia nada.
4. `MpagCliente.h`: combo `cbRepa` en el lugar de la etiqueta de la repartición, visible solo con
   lista. Se elige tocándolo o con la tecla **R** (pasa a la siguiente). Al cambiar, el cliente
   pasa a ser el de esa fila y `LeeCCDatos()` recalcula la repartición (`ClienteBenef`), el saldo
   de caja y las variables de voucher; el check de ticket común solo queda con la 17.

Todo lo demás toma la repartición elegida sin cambios: el registro 9999 (SAP, cobradora,
reproceso), las promos por repartición, el saldo de caja (lectura y descuento, ver la entrada
anterior) y la Mutual Comodín (solo con la 9).

### De paso: clientes que la caja no podía identificar

Al probar con un cliente de la repartición 17, `ErrorSql.txt` mostró que `BuscaClientePorCod`
fallaba con "No se puede convertir un objeto DBNull": el cliente tenía NULL en `SALDOMUT`,
`USADOMUT` y `NOPERCEPIVA`, la conversión reventaba y la caja decía que la cuenta no existe.
No era de este cambio: el mismo código ya estaba antes dentro de `BuscaClientePorCod`, y
`BuscaClientePorNom` tenía las mismas líneas.

Medido el 2026-09-11: NULL en `SALDOMUT` / `USADOMUT` / `NOPERCEPIVA` en 20 clientes, en
`PERCEPCION` en 40 y en `PERTISSH` en 47. Ahora, en los dos mapeos, un NULL vale 0 / false /
'N' (sin percepción marcada, sin mutual, y la percepción de IVA se evalúa como en cualquier
cliente). Los datos de la base no se tocaron.

### A tener en cuenta

- Cada identificación de cliente hace una consulta más al SQL (la lista).
- Si el cliente tiene la 17 y ninguna otra repartición que se pueda ofrecer ese día, no aparece
  el combo pero igual queda la 17 (antes el ranking podía elegir otra).

---

## 2026-09-11 - Saldo de caja: con varias reparticiones no se descontaba

### Contexto

Desde que el padrón pasó a `CLIENTE_REPARTICION` (un cliente puede tener varias reparticiones,
cada una con su `SALDOCAJA`), el saldo de caja de las promos se leía y se descontaba mal para los
clientes con más de una:

1. **La lectura** (`spLeeSaldoPromoCli`) no filtra por repartición ni por estado, y no tiene
   `ORDER BY`: el POS usaba el saldo de una fila cualquiera, incluso de una repartición dada de
   baja.
2. **El descuento** (`spUpdConsumoCli`) ya tenía el parámetro `@prepa`, pero el POS no lo mandaba.
   Sin él, el SP solo descuenta si el cliente tiene **una** fila en `CLIENTE_REPARTICION`: con dos
   o más **no descontaba nada**, y el cliente podía volver a usar el mismo saldo en la próxima
   compra. Sin ningún error a la vista.

Medido el 2026-09-11 en la base: 6.381 clientes tienen más de una repartición, y 5.277 de ellos
tienen saldo de caja mayor a cero.

### Cambios

1. **SQL (base productiva, creado el 2026-09-11):** SP nuevo `spLeeSaldoPromoCliRepa @pcod, @prepa`,
   que devuelve el saldo de caja de esa repartición (solo filas activas y sin baja). El
   `spLeeSaldoPromoCli` viejo **no se tocó**: lo siguen usando las cajas con el ejecutable
   anterior.
2. `Controles/FuncClientes.cs`:
   - `ActualizaConsumoCli` manda `@prepa` con la repartición del cliente (`-1` si no hay).
   - `LeeSaldoPromoCli(cod, repa)` nueva: con repartición usa el SP nuevo; sin ella, el viejo. La
     firma anterior queda y delega con `-1`.
3. `MPAGO.CPP`, `LeeSaldoConsumo()`: pasa `Dump::actCliente->Repa`.

La repartición es la que devuelve `spGetCliente` (y, cuando exista la selección en caja, la que
elija el cajero), la misma con la que se decidió aplicar la promo.

### Despliegue

El SP nuevo ya existe, así que el ejecutable nuevo se puede instalar sucursal por sucursal. Las
cajas viejas no cambian de comportamiento.

---

## 2026-09-11 - Voucher mayorista con los datos del cliente

### Contexto

Pedido como extensión del HU03: el voucher de la promo mayorista (`[voucher170]` de
`mensajes.ini`) tenía líneas en blanco para completar a mano. Ahora se completa solo con los
datos del cliente identificado en la venta. Por ahora es solo para la repartición 17; si gusta,
se extiende al resto.

La plantilla ya podía usar las variables `@CC_*@` (las publica `LeeCCDatos()` al elegir el
cliente), pero había tres problemas:

1. **Las variables de voucher no se vaciaban nunca.** Son globales y guardan el último valor,
   así que un voucher de un ticket sin cliente salía con los datos del cliente de una venta
   anterior de la misma corrida. Ya pasaba con el voucher 20 de cobranza de cuenta corriente.
2. **Al reprocesar el dump y en la caja cobradora no se publicaban**: ahí `LeeCCDatos()` no
   corre (el cliente se reconstruye desde el registro `func=2 / nro=9999`), y el voucher salía
   vacío o con el cliente de otra venta.
3. **No había variable para el email**, aunque `spGetCliente` ya lo trae.

### Cambios

1. `MPAGO.CPP`: función nueva `PublicarVoucherCC(bool vaciar)`, con el bloque que antes estaba
   dentro de `LeeCCDatos()` más la variable nueva **`@CC_EMAIL@`**. Con `vaciar=true` publica
   todas vacías.
2. `LeeCCDatos()`: guarda el email del cliente y llama a `PublicarVoucherCC(false)`.
3. `ProcMpag()`, bloque 9999: vuelve a publicar las variables desde el registro (y copia
   `c_dnicompr` / `c_nomcompr` igual que `LeeCCDatos()`). El email no viaja en el registro: al
   reprocesar y en la cobradora sale vacío.
4. `DUMP.CPP`, `ResetPOSAcumInternal()`: llama a `PublicarVoucherCC(true)` en cada ticket.

### Configuración (no versionada: `bin/` está ignorado)

- `mensajes.ini`, `[voucher170]`: las líneas en blanco pasan a `@CC_COD@`, `@CC_NOM@`,
  `@CC_CUIT@`, `@CC_DIREC@`, `@CC_LOCAL@`, `@CC_TELEF@`, `@CC_EMAIL@` y `@TICK_NRO@`.
- La promo que emite el voucher 170 tiene que tener **`marcacli = 17`** para que solo se aplique
  al cliente mayorista.

### A tener en cuenta

- No hay nombre y apellido por separado: el padrón trae solo la razón social (`rs`).
- `@CC_DNI@` es el código del cliente (el POS asume COD == DNI), por eso la plantilla usa
  `@CC_COD@`.
- Razón social, dirección y localidad vienen cortadas a 30 caracteres; el email no se corta.

---

## 2026-09-04 - Arqueo remoto: la caja se tildaba leyendo el archivo de otra caja

### Contexto

Reportado el 2026-09-04: una caja quedo tildada al hacer el arqueo de un cajero flotante, no
salio la impresion y hubo que reiniciarla. En el server el archivo de venta rapida del cajero
figuraba abierto.

`QuickVentas()` graba el resumen de venta del cajero **escribiendo los objetos enteros** al
archivo (`write(h, acc, sizeof(Acum))`), y la clase `Acum` tiene como segundo campo el puntero
`char *_des`. O sea que en el archivo del server queda grabada **una direccion de memoria del
proceso de la caja que lo escribio**.

Del otro lado, `IncorporeOneFile()` leia esos registros sobre un `Acum acSrc` **local**, que se
construye con su `_des = new char[80]` legitimo. El `read()` lo pisaba con la direccion ajena y,
al salir del bloque, `~Acum()` hacia `delete` sobre esa direccion **en el heap de la caja que
esta haciendo el arqueo**. De ahi el cuelgue. Como el destructor corre antes del `close(h)`, el
archivo del server quedaba abierto: exactamente lo que se vio.

Es intermitente porque solo se leen registros `Acum` si el archivo trae cobranzas de servicios,
envases recuperados o envases vendidos; si esos tres bloques vienen en cero (el caso comun) no
se lee ninguno y no pasa nada. Los dos archivos del incidente lo confirman: el de la caja 2 no
tenia ninguno, y el de la caja 4 traia **un** envase recuperado (codigo 9609) con el campo del
puntero en `0x07038FF8`.

El fix del 2026-08-18 (comparticion explicita, escritura atomica y logging) no tocaba esto.

### Cambios (`DUMP.CPP`)

**1. Se lee sobre un espejo, no sobre un `Acum`**

Struct nuevo `QuickAcum` bajo `#pragma pack(1)`, con el mismo layout que `Acum` pero con el
puntero declarado como un `int` inerte que se ignora. No tiene constructor ni destructor, asi
que ya no hay ningun `delete` sobre memoria ajena. El formato del archivo **no cambia**, para
que siga funcionando entre cajas con versiones distintas del ejecutable. Un `typedef` de
chequeo hace fallar la compilacion si alguien cambia `Acum` y los tamanos dejan de coincidir.

**2. Toda lectura se valida**

`ReadCantQuickFile()` y `ReadRegQuickFile()` verifican que el `read` haya traido los bytes
pedidos, y que la cantidad de registros declarada este entre 0 y `MAX_QUICK_ITEMS` (500). Antes
ninguna lectura se chequeaba: un archivo truncado o corrupto podia meter un `cant` de millones y
el `for` se quedaba creando acumuladores para siempre. Ahora se corta la incorporacion de ese
archivo y queda la linea en el log; el arqueo sigue con las demas cajas.

**3. `IncorporeOneFile` abre de solo lectura**

Pasa de `O_RDWR` a `O_RDONLY`: no escribe nada y no hay motivo para pedir escritura sobre un
archivo del server.

**4. El arqueo saltea los `.tmp`**

`IncorporaVentaRemota()` busca con la mascara `<cajero><fecha>.*`, que tambien trae el temporal
`<cajero><fecha>.<caja>.tmp` que introdujo el fix del 08-18. La exclusion de la propia caja
compara los ultimos 4 caracteres (`.003`) y con `.tmp` nunca daba, asi que un temporal huerfano
(por una caida entre la escritura y el `MoveFileEx`) se hubiera incorporado como si fuera un
archivo publicado.

### Pendiente

Sin compilar en VS2008. Para validar: arqueo de un cajero flotante cuando alguna de las otras
cajas registro envases recuperados, envases vendidos o una cobranza de servicios; antes de este
cambio ese arqueo tildaba la caja.

---

## 2026-09-02 - Parking: el mensaje del cierre se muestra en dos lineas

### Contexto

El endpoint `autorizacion-cierre-caja` devuelve un campo **`mensaje`** que se muestra tal cual
en el alerta cuando la aplicacion de Parking todavia no hizo su cierre. El texto crecio y ahora
viene partido con un `\n` desde el servidor, pero el alerta lo recibia entero en el primer
renglon (`Alert(msgConsu, "")`): el `\n` no lo corta y el sobrante quedaba fuera del ancho del
`AlertForm` (458 px, Tahoma 12 bold: entran unos 45 caracteres por linea).

### Cambios

**1. `AlertDosLineas()`** (`ALERT.CPP`, prototipo en `POS.H`)

Funcion nueva al lado de `Alert`. Corta el mensaje en el primer `\n`: lo de antes va al
renglon de arriba del alerta y lo de despues al de abajo. Si no hay salto de linea se comporta
igual que `Alert(msg, "")`. Los saltos que sobren (la form tiene dos renglones nada mas) y los
`\r` se reemplazan por espacios para que no salgan como cuadraditos en el Label.

**2. Los dos puntos que consultan el cierre**

- `PLU.CPP:830` (`plu_`, no se puede facturar sin el cierre) -> `AlertDosLineas(msgConsu)`.
- `OperPromosServ.cpp:99` (`IngIdParking`, no se puede operar sin el cierre) -> los **dos**
  alertas, el del cierre faltante y el informativo que sale cuando el cierre si esta hecho
  pero el endpoint igual manda un `mensaje`.

En ambos archivos el buffer `msgConsu` paso de **100 a 200** bytes, junto con el `maxlen` del
`Strings::StringToChar`: con 100 el mensaje nuevo se truncaba antes de llegar al `\n` y el
corte no se podia hacer.

### Pendiente

Sin compilar en VS2008 ni probar contra el endpoint real.

---

## 2026-09-01 - Precios puntualizados: el ticket no aplica promociones

### Contexto

El `mplu.dbf` puede traer un campo **`seq`** con el numero de pedido con el que el sistema envio
un **precio puntualizado** para el articulo. `PLU.CPP` ya lo lee al fichar y lo guarda en
`dplu.precpuntual` (`PLU.CPP:919`, no confundir con `ppuntual`, que es el pedido de Ecommerce /
PedidosYa). Hasta ahora el campo se usaba para una sola cosa: renombrar el PLU 99029 a
"Gaseosa x 3 Lts" en la impresion (`PLU.CPP:1489` y `:1560`).

Un precio puntualizado ya viene negociado por sistema, asi que encima no corresponde
promocionarlo.

### Cambios

**1. Marca del ticket** (`PROMOS.cpp`, `promo.h`, `PLU.CPP`, `DUMP.CPP`)

Global nueva `ticketPrecPuntual`. La pone **`ProcPlu()`** (`PLU.CPP:1294`), al lado del
`if (p->ppuntual > 0)` que ya estaba ahi, cuando el renglon no esta anulado y trae
`precpuntual > 0`. Se pone en `ProcPlu` y no al fichar para que **tambien se reconstruya al
reprocesar el dump** tras un reinicio, que es justo cuando se recalculan las promos. La limpia
`ResetPOSAcumInternal` (`DUMP.CPP`), junto a `CCTicketComun`; no hace falta persistirla en CMOS
porque sale del `trans.dbf`.

El dato **ya se persistia**: el walk posicional de `DDplu_` contra la tabla `xxDDplu`
(`FUNCS.H:685`) da exacto -- 29 campos -- y `precpuntual` cae en la columna **`TICKET`** del DBF.
No hubo que agregar campo ni tocar el esquema (a diferencia de `tipoCompElegido` en el HU03).

**2. Apagado de las promociones** (`PROMOS.cpp`)

`ticketPrecPuntual` se suma al gate de las cuatro funciones: `CalcularPromosAntesMP()`,
`AplicarPromociones()` y los dos bucles de `ApliPromoCobra()` (simulacion y aplicacion). Tiene que
estar en las cuatro: si se apagara solo en la de aplicacion, el total simulado antes de los medios
de pago mostraria un descuento que despues no se hace.

**Apaga las promociones de la venta entera**, no solo las del renglon con precio puntual: el motor
evalua expresiones sobre los acumuladores del ticket completo (`PromoDef::Evaluate`) y no tiene
nocion de "este renglon no participa".

**3. Caja cobradora** (`TransSql/DbTrans.cs`, `PLU.CPP`)

`InsertPlu` mandaba **`@ticket` en cero fijo**, con lo cual el precio puntualizado se perdia en el
viaje a SQL y la cobradora volvia a aplicar las promociones que el POS habia apagado. Ahora manda
`item.PrecPuntual` y `GetItem` lo lee de vuelta. La propiedad `MDPlu.PrecPuntual` ya existia en
`ParaTrans.cs` pero **no la cargaba nadie**: se completa en el bloque `FACTSQL` de `ProcPlu`
(`unplu->PrecPuntual`), al lado de `Ppuntual`. Mismo defecto que se corrigio para el `DMpag` 9999
en la entrada del 2026-08-26.

### A tener en cuenta al probar

El `mplu.dbf` de `bin/pos` (15.267 articulos, del 25/08) **no tiene la columna `SEQ`**: sus 41
campos no la incluyen. `dbf::Get` con un campo inexistente devuelve la cadena vacia
(`DB.CPP:675`), asi que `precpuntual` queda en 0 y el gate no dispara nunca. El cambio es inocuo
con la base actual, pero **para probarlo hace falta un mplu que traiga el campo**.

---

## 2026-08-31 - Promos: exclucli no se aplicaba salvo que la promo tuviera marcacli

### Contexto

El usuario reporto que las promos de voucher con `exclucli = 9` en el `promo.ini` se imprimen
igual cuando el cliente es de reparticion 9. `ClienteBenef` es la reparticion del cliente
(`MPAGO.CPP:749`, `ClienteBenef = Dump::actCliente->Repa`).

`ExcluCli` se consultaba en solo dos lugares de todo el codigo, y los dos estaban anidados
adentro de `if (promo->MarcaCli > 0)`:

```cpp
if (promo->MarcaCli > 0){
    actMarcaCli = promo->MarcaCli;
    if (ClienteBenef > 1){
        if (promo->ExcluCli > 0 && promo->ExcluCli == ClienteBenef)
            continue;                  // unico lugar donde exclucli hacia algo
        ...
    }
}
else
{
    promo->Evaluate();
    promo->ApplyAction();              // se aplicaba sin mirar ExcluCli
}
```

Una promo sin `marcacli` -el caso tipico de los vouchers- deja `pd->MarcaCli` en 0
(`atoi("")`), toma la rama `else` y ejecuta la accion directo: la exclusion nunca se leia. Era
codigo muerto para esa promo.

`ApliPromoCobra()` era todavia peor: no mencionaba `ExcluCli` en ningun lado, y ademas descarta
las promos con `MarcaCli > 0`, con lo cual solo corria las que jamas chequeaban la exclusion.

### Parche

**`SRC/Functions/PROMOS.cpp`:**

- `CalcularPromosAntesMP()` y `AplicarPromociones()`: el chequeo de `ExcluCli` sale de adentro
  del `if (MarcaCli > 0)` y pasa a evaluarse para toda promo, apenas se descarta que tenga
  errores de runtime. Tiene que estar en las dos funciones: si se excluyera solo en la de
  aplicacion, el total simulado antes de los medios de pago mostraria un descuento que despues
  no se aplica.
- `ApliPromoCobra()`: se agrega el mismo chequeo en sus dos bucles (simulacion y aplicacion),
  donde antes no existia.
- `PromoDef::PromoDef()`: se inicializan `MarcaCli` y `ExcluCli` en 0. `ReloadPromos()` siempre
  los asigna desde el `.ini`, pero `CargaPromosExtra()` (promos "fiel") no toca `ExcluCli` y
  solo asigna `MarcaCli` si viene > 0, asi que quedaban con basura de memoria. Con el chequeo
  viejo esa basura casi no molestaba; ahora que `ExcluCli` se consulta en TODA promo, saltearia
  promos al azar.

### Pendiente, detectado en el mismo analisis

- `AplicarPromociones()` no resetea `actMarcaCli` en cada vuelta del bucle, cosa que
  `CalcularPromosAntesMP()` si hace (`actMarcaCli = 0;`). Una promo sin `marcacli` que corra
  despues de una con `marcacli` hereda el valor de la anterior y se lo lleva a `Plugin.cpp:800`.
- `CargaPromosExtra()` tampoco asigna `Descrip`, `CodPlu` ni `NumTarjeta`, que siguen sin
  inicializar en el constructor. `Descrip` es el mas riesgoso: se usa como `pluAdicText`.
- Queda evaluado (no implementado) el soporte de listas separadas por coma en `marcacli` y
  `exclucli`. Ojo: hoy `atoi("2,8")` devuelve 2 en silencio, asi que un `.ini` con listas no
  debe desplegarse antes que el ejecutable que las entienda.

---

## 2026-08-31 - SyncWorker: un ticket colgado bloqueaba la cola y se perdia en silencio

### Contexto

El `bin/LogAPIVentas.txt` del 2026-08-31 muestra el comprobante 121
(`adf4c08c-b4ae-4d3c-b736-6ef22361adc8`) reintentandose una y otra vez con
"Se excedio el tiempo de espera de la operacion". No es lentitud general del webapi: los dos
tickets anteriores (10:03 y 10:04) sincronizaron en menos de un segundo. Los cuatro fallidos
cortan a los 5,0 segundos exactos, que es el `request.Timeout = 5000` del propio POS.

Ese timeout es **ambiguo**: la respuesta no volvio a tiempo, pero el webapi puede haber
grabado el comprobante igual. Se confirmo en la base central, donde el ticket quedo insertado
tres veces: como el endpoint no valida ni deduplica, cada reintento agrega otra copia. Es la
causa #2 de duplicados que quedo abierta en la entrada del 2026-08-10.

Del lado del POS, ademas, el fallo se amplificaba:

- `ProcesarLote()` hacia `break` ante cualquier error transitorio, asi que un solo ticket
  problematico frenaba a todos los que tenia detras (en el log: "procesando 2 ticket(s)" con
  un unico resultado registrado).
- Al llegar a `MAX_INTENTOS` el ticket pasaba a `ERROR_PERMANENTE` sin ningun aviso: la fila
  queda en `ticketsync.db`, pero nadie consulta ese SQLite.
- La rama de error permanente (4xx) llamaba a `MarcarError`, que deja la fila en `PENDIENTE`
  hasta los diez intentos, de modo que se reintentaba igual pese al comentario que decia lo
  contrario.

### Parche

**`LibEntidades/Alberdi/Syncworker.cs`:**

- `EnviarAlEndpoint()` clasifica el fallo de transporte en `ClasificarErrorTransporte()`:
  `SyncErrorConexionException` cuando no se llego a establecer la conexion (el servidor nunca
  vio el ticket, reintentar es inofensivo) y `SyncErrorTimeoutException` cuando vencio el
  timeout (ambiguo, puede haberse grabado igual).
- Solo el error de conexion corta el lote. Un timeout o un 5xx registran el fallo y siguen con
  el ticket siguiente, con un tope de `MAX_FALLOS_SEGUIDOS` (5) fallos consecutivos por ciclo.
- El 4xx va derecho a `ERROR_PERMANENTE` con `MarcarErrorPermanente()`, sin gastar diez
  intentos.
- Todo ticket que deja de reintentarse queda anotado en `bin/TicketsNoSincronizados.txt` con
  su payload completo, ademas del aviso en el log.
- `TIMEOUT_MS` sube de 5000 a 15000 y se agrega `ReadWriteTimeout`, porque `Timeout` solo
  cubre hasta la llegada de los headers (el 2026-08-12 un POST tardo 59 segundos con el
  timeout puesto en 5). Achica la ventana del duplicado, no la elimina.

**`LibEntidades/Alberdi/Ticketsyncrepository.cs`:**

- `MarcarError()` ahora devuelve el estado en que quedo la fila, para que el worker sepa
  cuando avisar. Se agrega `MarcarErrorPermanente()` y ambos comparten `ActualizarEstado()`.

### Pendiente del lado del webapi

La duplicacion solo se cierra del todo haciendo el endpoint idempotente por `Seq`: indice
unico sobre esa columna y responder 200/409 si ya existe. El `Seq` ya viaja en el payload y es
identico en todos los reintentos, porque se envia el JSON guardado en el buffer local. Queda a
cargo del webapi.

---

## 2026-08-28 - Impresora fiscal: la leyenda de fin de semana se enviaba siempre, vacia

### Contexto

Revisando el `errormain.txt` del 2026-08-28 aparecio, en el log de comunicacion con la
impresora (`bin/log.pos`), que el cierre de cada comprobante manda un comando de leyenda con
el texto vacio y la impresora lo rechaza:

```
PC==>PRN: '{9E}|5|08||D|t'
PRN==>PC: '0000|B210'
```

El `B210` es un estado de error del fiscal: el comando se descarta. Pasaba en los ocho tickets
del `bin/log.1` del 2026-08-26 y en el del 2026-08-28, o sea en todas las ventas.

La causa es una comparacion mal escrita en `PrintClose()`. `leyendaFinde` es un
`char[51]` (`VARIAB.CPP:284`), no un puntero: `leyendaFinde != 0` evalua la direccion del
array, que nunca es nula, asi que la condicion daba siempre verdadero. La leyenda solo se
carga cuando corresponde una promocion con cupon (`PROMOS.cpp:810`) y se limpia en
`ResetPOSAcumInternal` (`DUMP.CPP:2759`); el resto del tiempo la cadena esta vacia y se
mandaba igual, junto con el `SetPie(".", 14)` que la acompana.

### Parche

**`SRC/Devices/PPR250.cpp` (lineas 1090 y 1106) y `SRC/Devices/PrinterTermica.cpp`
(lineas 1002 y 1018):**

- `if (leyendaFinde != 0)` pasa a `if (leyendaFinde[0] != 0)` en los cuatro lugares (la rama
  de ticket/factura con transparencia fiscal y la rama del `else if` de condicion IVA), de
  manera que se mire el contenido de la cadena y no la direccion del array.

Con esto el comando de leyenda -y el punto del pie- solo salen cuando la promocion realmente
cargo un texto, y desaparece el `B210` de cada cierre.

**No corrige** la excepcion del 2026-08-28 20:14 (`ProcMpag` -> `WriteEOPFiscal`, "Un
componente externo produjo una excepcion"). Esa se produjo en el comando siguiente al cierre
`E|0|`, dentro de `Winfis.dll`, y el `B210` venia repitiendose sin consecuencias en todos los
tickets anteriores. El comprobante de esa venta se emitio bien (ticket 115).

---

## 2026-08-26 - HU03: cliente mayorista puede elegir ticket comun

### Contexto

Requerimiento HU03 (`bin/Cliente.Mayorista.txt`). Hoy, al seleccionar un cliente, el POS emite
automaticamente ticket factura A o B segun la condicion ante el IVA (`ProcMpag`, bloque
`nro == 9999`). Para los clientes de la **reparticion 17 (Cliente Mayorista)** se pide poder
elegir, opcionalmente, **ticket comun (83)**; el resto de los clientes no cambia.

El ticket comun del mayorista ademas no debe calcular percepciones ni llevar documento,
direccion ni razon social. Los tres requisitos salen del mismo interruptor: **`GlobalTF = 0`**.
No alcanza con `pf->TipoComprobante`, porque `PrintEncab()` de cada driver arranca en 83 y solo
pasa a la rama de factura si `GlobalTF != 0` (`PPR250.cpp:666`), pisando lo que haya quedado.
Las cuatro funciones de percepcion/recargo de `FACTU.CPP` (`FactuReca`, `FactuPercep`,
`FactuPercepTissh`, `FactuPercepIva`) ya estan gateadas por `GlobalTF`.

SAP lee `trans.dbf` y trata **`func = 2` + `nro = 9999`** como ticket factura. Como ese es el
unico registro que consume, la marca tiene que viajar adentro de el.

### Cambios

**1. Campo nuevo en el registro del cliente, sin tocar el esquema del DBF**
(`SRC/Include/FUNCS.H`)

- `DDmpag_`: se agrega `int tipoCompElegido` al final (0 = automatico segun `civa`, 83 = ticket
  comun elegido por el cajero).
- `xxDDmpag`: entrada `{ SZ_INT, 'I', "otrop" }` al final de la tabla.
- `dDbf_.dFld[]` pasa de 30 a 32 entradas. `xxDDmpag` ya usaba las 30 (29 campos + el
  terminador `{0}`), asi que la entrada nueva daba **error C2078 "too many initializers"** en
  VS2008. El walk de `trEncode`/`trDecode` corta por el terminador (`while(xf->ancho)`,
  `DUMP.CPP:200`), no por el tamano del array, y `xxDump[]` es un array de punteros: agrandarlo
  solo suma memoria estatica. **A tener en cuenta si se agrega otro campo a cualquier tabla.**

`crStr` (`DUMP.CPP:46`) define un esquema unico compartido por todos los tipos de registro, y la
columna `otrop` **no la usa el `DMpag`**: ya existe fisicamente, asi que los `trans.dbf` viejos
se siguen leyendo y los registros anteriores traen 0 (ABAP los trata como hoy). Mismo criterio
que `DPromo_.accionSeq` sobre la columna `que_anula` (`FUNCS.H:252`), en produccion desde el
2026-08-15.

**2. Eleccion en la pantalla de cliente** (`MpagCliente.h`, `OPC.H`, `VARIAB.CPP`)

- CheckBox `chkTicketComun`, oculto por defecto. Se muestra en `bEnter_Click` solo si
  `Dump::actCliente->Repa == REPA_MAYORISTA` (17) y no hay ticket empezado (`!inOper`): con el
  comprobante ya abierto la eleccion no tendria efecto.
- Con teclado se tilda con la tecla **X** (`AcceptKey`); en modo `_kbModo == 4` todas las teclas
  llegan al form salvo las que mapean a F8 (`Strings.h:249`).
- `btOk_Click` deja el resultado en la global nueva `CCTicketComun`, que `ResetPOS`
  (`DUMP.CPP`) y `Cancel_Click` limpian.

**3. Propagacion** (`MPAGO.CPP`, `TICKFAC.CPP`)

- `ForceCC()`: graba `mpag.tipoCompElegido = 83` cuando el cajero eligio ticket comun y la
  reparticion es la 17.
- `ProcMpag()`, bloque `nro == 9999`: si el registro trae 83, deja `GlobalTF = 0` y
  `pf->TipoComprobante = 83` en lugar del 81/82 por `civa`. Como la decision sale **del propio
  registro**, vale igual en vivo, al reprocesar el dump y en la caja cobradora.
- `ProcTickFac()`: dejaba `GlobalTF = 1` siempre que `flag` estuviera en 1, pisando lo que habia
  decidido `ProcMpag` (el `DTickFac` se graba despues del `DMpag`). Ahora respeta la eleccion.
- `ProcMpag()` restaura ademas `ClienteBenef` desde `mpg->reparticion`. En vivo es redundante
  (`ForceCC` lo acaba de grabar), pero al reprocesar el dump y en la caja cobradora quedaba en 0.
  **Cambia comportamiento**: las promociones gateadas por reparticion (`PROMOS.cpp:367`,
  `Plugin.cpp:798`) ahora tambien aplican en esos dos casos.

**4. Caja cobradora** (`TransSql/ParaTrans.cs`, `DbTrans.cs`, `Importa.cs`)

- `MDMpag`: propiedades `TipoCompElegido`, `Reparticion` y `CodPostal`.
- `InsertMPago`: `@otrop`, `@tipo` y `@ticket` pasan a mandar los valores reales. **Iban los tres
  en cero fijo**, con lo cual la reparticion del cliente se perdia en el viaje a SQL (y con ella
  el gate de promociones de la cobradora, `PROMOS.cpp:367`). `GetPago` ahora tambien los lee.
- `Importa.ToDbf`: cuando la venta se cobra como ticket (`GetTrans` devuelve `@pesticket = 1`,
  que es cuando existe un `func = 8` / `DFactu1`), se descartan los registros de ticket factura
  -- entre ellos el `func = 2 / nro = 9999`. Ese descarte ahora **no se aplica** si el registro
  trae `otrop = 83`: en ese caso el cliente y su reparticion tienen que llegar a la cobradora, y
  es el propio dato el que hace que alla tambien salga ticket y no factura. Los casos viejos
  (`otrop = 0`) se siguen descartando igual que antes.

**5. Condicion ante el IVA en el webapi** (`MPAGO.CPP`, funcion nueva `SetTipoIvaDoc()`)

Defecto preexistente, independiente del HU: `HeaderDoc.mTipoIva` **no lo seteaba nadie**, asi que
todos los comprobantes viajaban al webapi con el default del constructor (Consumidor Final,
`IdCondIva = 1`), incluso los ticket factura A de un Responsable Inscripto. `ClienteComprobante`
lo persiste como `@idcondiva`. Ahora se completa desde `c_condiva` en `LeeCCDatos()` y en el
bloque 9999 de `ProcMpag()`.

**6. `docActual` del bloque 9999 dejo de depender de `Dump::actCliente`** (`MPAGO.CPP`)

Se llenaba con `Dump::actCliente->Cod/Nombre/Direccion/RepaDes`, y `actCliente` solo existe
cuando el cliente se busco en SQL en esa misma corrida: al reprocesar el dump tras un reinicio y
en la caja cobradora es `nullptr`, con lo que el bloque tiraba `NullReferenceException` y el
`catch` de `ProcMpag` relanza (`throw "Error"`) sin que `ReprocActualTran` lo atrape -- ademas de
dejar sin ejecutar `GCStatic::ReleaseLockFromTrans`. Los datos salen ahora del propio registro
(`cc`, `nombre`, `direc`, `civa`, `reparticion`); la descripcion de la reparticion se toma de
`actCliente` solo si esta disponible.

**7. La letra del comprobante en pantalla** (`SRC/Devices/POSDISP.CPP`)

Con el ticket comun elegido, el ticket impreso salia bien pero la pantalla seguia mostrando el
cliente como `C/C [A]` o `C/C [B]`. `PrintTktTot()` sacaba la letra unicamente de `c_condiva`,
sin mirar `GlobalTF`, y `tickfac_()` la llama apenas se selecciono el cliente. Con `GlobalTF = 0`
no corresponde ninguna letra de factura: ahora muestra **`C/C [T]`** cuando `CCTicketComun` esta
activo, en los dos `sprintf` de la funcion (el normal y el de `globalCheckPriceOverflow`). Es
display puro, no toca la logica fiscal, y el ancho del texto no cambia.

Se usa `CCTicketComun` y no `!GlobalTF` a proposito: la global se restaura desde el registro en
`ProcMpag()`, asi que vale tambien al reprocesar el dump, y deja fuera los casos de cobranza de
cuenta corriente (`globalCobraCC`, `globalCCOnline`), que tienen `GlobalTF` en cero sin ser el
ticket comun del mayorista.

### Pendiente

- Alta de la reparticion 17 en la tabla `reparticiones` y el `repa` de los clientes: es dato, no
  codigo.
- Notas de credito: quedan como estan. Si el comprobante original fue ticket comun, la NC que
  corresponde es la 110 y `PrintEncab()` ya la produce con `GlobalTF = 0`. Falta ver, con un caso
  real, si la NC de una de estas ventas pasa por la identificacion de cliente: si pasa,
  `ProcNcMpag()` (`MPAGO.CPP:3016`) la llevaria a 112/113 y habria que aplicarle el mismo
  criterio que a `ProcMpag()`.
- `GetPago` (`DbTrans.cs`) arma el `MDMpag` con `Func = 4` en lugar de 2. Hoy es inocuo porque
  los registros importados vienen con `Towrite = false` y `WriteTrans` no los reinserta, pero es
  un bug latente: si alguna vez se pusiera en `true`, el `switch` caeria en `case 4` e intentaria
  `InsertPlu((MDPlu)reg)` sobre un `MDMpag`. No se toco.

---

## 2026-08-24 - Voucher de Mutual Comodin: imprimia el numero del ticket anterior

### Contexto

En una caja que recupera pedidos de e-commerce (impresion diferida, `prndelay = si`) se
reporto que el voucher de Mutual Comodin y el voucher de e-commerce salian con numeros de
ticket distintos, cuando deberian ser el mismo. Caso del 2026-08-17 14:26 (pedido 654519,
cliente TORREZ VERONICA): el comprobante fiscal emitido fue el 844 (`@|82` y `E|0|`
devuelven `00000844`, y el `DEop` de `trans.dbf` graba `TICKET=844`), el voucher de
e-commerce imprimio `Nro. Ticket: 844` y los dos ejemplares del voucher de Mutual
imprimieron `Nro Ticket: 843`.

Las dos plantillas usan la misma variable `@TICKET@` (`mensajes.ini`, `[voucher6]` y
`[voucher27]`), pero se escribia en dos momentos distintos:

- `MPAGO.CPP`, `mpago_()`: `VoucherVar("@TICKET@", pf->GetTickNro(GlobalTF))` al cobrar.
- `DUMP.CPP`, `WriteEOPFiscal()`: `VoucherVar("@TICKET@", ticket)` despues de `PrintClose()`.

`StackVoucher()` (`VOUCHER.CPP`) no difiere la resolucion: llama a `ExpandVoucher()`, que
reemplaza las variables y **congela** el texto; `PrintVouchers()` despues solo vuelca lineas
ya expandidas. El voucher de Mutual se apila durante `PrintMpag()` y se quedaba con el valor
viejo; el de e-commerce se apila en `WriteEOPFiscal()`, ya con el valor nuevo.

El valor viejo estaba mal porque `GetTickNro()` manda `*|<TipoComprobante>` y devuelve el
**ultimo comprobante emitido**: con impresion diferida el documento fiscal todavia no esta
abierto cuando se cobra, asi que devuelve el anterior. Peor aun, cual sea el anterior depende
de `pf->TipoComprobante` en ese instante, que recien queda definido al abrir el documento. En
este caso dio 843 (serie Factura B) solo porque la seleccion del cliente ya habia puesto
`pf->TipoComprobante = 82`; con el valor por defecto (83, tique) habria impreso 35484, de la
otra serie.

Ademas, con `prndelay` activo `PrintMpag()` corre **dos veces** para el mismo pago -- la
pasada diferida (que el driver descarta) y el replay de `ReprintDump()` desde
`WriteEOPFiscal()` -- y `StackVoucher()` no estaba gateado por `globalDelayPrint`. De ahi
salen los dos ejemplares del voucher de Mutual, comportamiento que se quiere conservar.

### Parche

**`SRC/Functions/MPAGO.CPP`:**

- `mpago_()`: se elimina la toma anticipada del numero de ticket para Mutual Comodin
  (`long mcticket = pf->GetTickNro(GlobalTF)` + `VoucherVar("@TICKET@", mcticket)`). Queda
  solo `@IMPORTEMC@`, que si depende del importe cobrado y esta disponible ahi.

- `PrintMpag()`: el bloque que apila el voucher del medio de pago pasa a correr solo en la
  pasada que tiene el documento fiscal abierto (`!(prndelay && globalDelayPrint)`), y para
  el medio 34 (Mutual Comodin) refresca `@TICKET@` con `pf->GetTickNro(GlobalTF)` justo
  antes de apilar. Para conservar los dos ejemplares que antes generaban las dos pasadas, en
  modo diferido se apila el voucher dos veces (Original y Duplicado) desde el replay.

**`SRC/Functions/CORRI.CPP`:**

- `DoCorriAll()` (anulacion total del ticket) llama a `ResetVouchers()` despues de su propio
  `ReprintDump()`, para descartar el voucher del medio de pago que ese replay deja apilado.
  Un ticket anulado no debe emitir un voucher firmable. Descarta tambien cualquier otro
  voucher pendiente de ese ticket (p. ej. cupones de promocion), que en un ticket anulado
  tampoco corresponde emitir.

Efecto: en cajas con `prndelay` siguen saliendo dos ejemplares y en cajas sin `prndelay`
sigue saliendo uno, en ambos casos con el numero de comprobante definitivo.

### Alcance y pendientes

- No se toco `PrintNcMpag()` (notas de credito), que conserva el bloque original.
- Los vouchers de Tipre (`[voucher...]` con `IDTRXTIPRE`) tambien usan `@TICKET@` y hoy lo
  reciben de `WriteEOPFiscal()` del ticket **anterior**; `TarjOnlineTipre.h` repite ademas el
  patron de leer `GetTickNro()` antes de tiempo. Mismo defecto latente, sin corregir.
- Ticket anulado: no se emite el voucher. En `CancelOperacion()` (`MPAGO.CPP`) sale solo,
  porque hace `TruncTrans()` y no hay replay que apile nada; antes lo apilaba la pasada
  diferida y se imprimia igual. En `DoCorriAll()` (`CORRI.CPP`) hacia falta corregirlo
  aparte, porque hace su propio `ReprintDump()`: ver el parche de ese archivo mas arriba.

---

## 2026-08-20 - Carga manual de cupon Prisma: letras en el numero de autorizacion

### Contexto

En las cajas de autocobro, la carga manual del cupon Prisma
(`btnCargaManual` de `TarjOnlineTouch`, agregada el 2026-08-15) se completa desde
`frmCuponManualPrisma`, que solo tiene el teclado touch heredado de `BaseDialog`: los
digitos 0 a 9, sin letras. Pero el codigo de autorizacion que imprime el cupon fisico
puede ser alfanumerico, asi que habia cupones que no se podian cargar.

El teclado corto del `Buscador` (`Buscador.h`) ya resolvia lo mismo para la busqueda por
descripcion: cada tecla lleva un `Tag` con sus caracteres (`ABC2`, `DEF3`, ...) y
`CellButton_Click` va ciclando entre ellos mientras se toque la misma tecla, con un timer
de un segundo que confirma la eleccion. Se adapto esa idea al campo de autorizacion.

### Parche

**`SRC/Forms/frmCuponManualPrisma.h`:**

- `Boton_Click` pasa a tener dos caminos. Con el foco en Nro Lote o Nro Cupon el
  comportamiento es el de siempre (numerico puro). Con el foco en Nro Autoriz entra la
  logica multi-tap: el primer toque escribe el digito y cada toque siguiente de la misma
  tecla, dentro de un segundo (`tmrMultiTap`), reemplaza ese caracter por la letra que
  sigue. El orden es digito primero (`2ABC`, `3DEF`, ... `9WXYZ`), al reves que en el
  Buscador, para que quien carga solo numeros no note ningun cambio.
- El caracter tentativo se escribe directo en el campo (no en una preview aparte como el
  Buscador) y `lblTeclas` muestra las opciones de la tecla en curso con la elegida entre
  corchetes. `lblAyudaLetras` explica el mecanismo de forma permanente.
- El ciclo se cierra -y el caracter queda confirmado- por timeout, al tocar otra tecla, al
  cambiar de campo (`SetFocusTo` / `TbGotFocus`), con Borrar (`bBorra_Click`), con Enter
  (`bEnter_Click`), con la flecha izquierda (`ProcessHotKey`), al aceptar y al cancelar.
- `txtNroAutor` queda en `CharacterCasing::Upper` y con un `KeyPress` propio
  (`txtAlfaNum_KeyPress`) que acepta A-Z y 0-9; antes no tenia ninguna validacion.
  `TjOnline.cpp` ya hacia `ToUpper()->PadLeft(6, '0')` sobre este valor, asi que el largo
  maximo de 6 y las mayusculas se mantienen.
- `Boton_Click` ademas chequea que `tb` sea realmente un `TextBox` antes de usarlo (antes
  hacia `dynamic_cast` y desreferenciaba el resultado sin control).

Sin cambios en `TarjOnlineTouch.h`: el dialogo se sigue abriendo igual.

---

## 2026-08-18 - PrismaECR: lista propia de cupones, recargo financiero propio, y trazas para el recargo que queda en $0.01

### Contexto

Los cupones de PrismaECR se guardaban en `Dump::TarjPrisma`, la lista de la integracion
"Verifone Prisma" (la vieja), aprovechando que `TransPrismaECR` hereda de `TransVerifone`.
`Dump::TarjPrismaECR` existia pero se usaba solo para anulaciones. Como consecuencia, el
recargo financiero de las tarjetas ECR se facturaba dentro del loop de Prisma, mezclado
con el de la otra integracion.

Ademas sigue abierto un bug reportado 4 veces (dos de ellas la semana del 2026-08-11): en
las cajas con PrismaECR habilitado, el renglon de recargo financiero (PLU 99997) queda
facturado en **$0.01** en vez del monto que corresponde. La pantalla muestra el interes
correcto y la tarjeta se autoriza por el importe correcto con recargo incluido, asi que
el valor se pierde en algun punto entre el calculo y la facturacion. Tres hipotesis
previas fueron descartadas por el usuario, y una cuarta (que `TransPrismaECR` sombreara la
propiedad `ImporteRecargo`) se verifico y tambien se descarto: hereda limpio.

### Parche

**`SRC/Forms/frmPrismaECR.h`:** los cupones ECR pasan a guardarse en `Dump::TarjPrismaECR`
(su lista propia) y `LlenarLvw()` la recorre con el tipo correcto (`TransPrismaECR` en vez
de `TransVerifone`).

**`SRC/Functions/MPAGO.CPP`:** loop propio de recargo financiero para
`Dump::TarjPrismaECR`, con su `FacturarRecargo()` y su confirmacion de descuentos por
medio de pago, en linea con los que ya existian para Posnet, Prisma y SmartPoint.

### Trazas de diagnostico del recargo $0.01

Se agrego una cadena de `WLog` con el prefijo comun `RECAFIN.` que permite seguir el
recargo desde su origen hasta el renglon facturado, para resolver el bug en la proxima
ocurrencia en vez de seguir deduciendo:

- `frmPrismaECR.h` - `RECAFIN.ECR - Calculado`: tasa, monto, descuento por medio de pago y
  el `ImporteRecargo` resultante, en el momento del calculo.
- `frmPrismaECR.h` - `RECAFIN.ECR - AlGuardar`: el valor con el que el cupon entra a la
  lista, DESPUES de la espera de la autorizacion (ventana de hasta 2 minutos).
- `MPAGO.CPP` - `RECAFIN.POSNET|PRISMA|ECR|SMARTPOINT - Total a facturar`: el total de cada
  lista antes de facturarlo, mas un renglon por cupon en los loops de Prisma y ECR. El
  total se imprime con `%.17lg` para distinguir un 0.01 exacto de un residuo de redondeo.
- `PLU.CPP` - `RECAFIN.FACTURA` (dentro de `FacturarRecargo()`): el valor recibido, el
  string devuelto por `BDecimal::ToString()`, el decimal parseado, `precuni` y el importe
  final. Es el que separa "llego mal desde el medio de pago" de "se corrompio en la
  conversion".

### Nota sobre la conversion de `FacturarRecargo()`

La auditoria de esa cadena dejo dos defectos anotados, no corregidos aca: `DecToString()`
escribe en un buffer estatico global (`rgch`), por lo que no es reentrante ni thread-safe,
y `BDecimal::ToString()` lo copia recien en la linea siguiente; y el separador decimal se
emite hardcodeado como `.` mientras que `Convert::ToDecimal(String^)` parsea con la
cultura del sistema, lo que rompe si alguna caja se configura con cultura es-AR.

---

## 2026-08-08 - QuickVentas: archivos de venta rapida agarrados en el server, arqueo de cajero flotante sin impresion

### Contexto / sintoma

A veces, al hacer un arqueo, no salia la impresion porque el archivo de ventas generado
por otra caja quedaba "agarrado" en la carpeta compartida del server y no se podia leer.
La solucion manual era reiniciar la caja para liberar el archivo.

Al cerrar sesion un cajero, `QuickVentas()` graba en la carpeta compartida un binario con
el resumen de venta de ese cajero en esa caja. Un cajero "flotante" (que vende en varias
cajas), al hacer arqueo, dispara `IncorporaVentaRemota()`, que busca TODOS los archivos
de ese cajero en las demas cajas y los suma con `IncorporeOneFile()`.

### Causa

1. `QuickVentas()` e `IncorporeOneFile()` eran las unicas funciones del proyecto que
   abrian archivos de la carpeta compartida con `open()`/`creat()` planos, sin modo de
   comparticion explicito. El resto del codigo usa siempre `sopen()`/`_sopen()` con
   `SH_DENYNO`/`SH_DENYRW`, necesario porque sin flag explicito el runtime intenta modo
   "compatibilidad" (estilo DOS), no soportado en unidades de red (SMB): puede degradar a
   un lock mas restrictivo de lo esperado o directamente a sharing violation cuando
   escritor y lector se cruzan.
2. Carrera real entre escritor y lector: si un cajero cierra sesion en una caja mientras
   se dispara un arqueo de ese mismo cajero en otra, pueden pisarse.
3. `IncorporeOneFile()` no logueaba nada si `open()` fallaba: el arqueo seguia adelante
   como si esa caja no tuviera ventas, sin dejar rastro. Por eso el sintoma era "no sale
   la impresion" sin ningun aviso.

### Parche

**Archivo:** `SRC/Kernel/DUMP.CPP`

1. `sopen()` con modo de comparticion explicito: `SH_DENYRW` para el temporal de escritura
   en `QuickVentas()`, `SH_DENYNO` para la lectura en `IncorporeOneFile()`, siguiendo el
   mismo patron que el resto del proyecto.
2. Escritura atomica: `QuickVentas()` ya no escribe directo sobre el nombre definitivo.
   Escribe a `<archivo>.tmp` y al cerrar publica con
   `MoveFileExA(..., MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)`. Un lector nunca
   puede toparse con el archivo a medio escribir ni competir por el handle con el escritor.
3. Logging con `WLog()` en los tres puntos de fallo (crear el temporal, publicar via
   MoveFileEx, abrir el remoto para el arqueo), que antes fallaban en silencio.

Compilado el 2026-08-08. En produccion desde el 2026-08-18. Pendiente: validar el
escenario real (cierre de sesion de un cajero flotante en una caja mientras se dispara el
arqueo de ese mismo cajero en otra).

---

## 2026-08-18 - Parking: no se factura en el POS mientras la aplicacion de Estacionamiento no tenga hecho su cierre

### Contexto / objetivo

En las cajas con `procesaParking` habilitado, el POS consulta a la aplicacion que factura el
estacionamiento si ya se realizo su cierre de caja. Si el cierre NO esta hecho, no se permite
facturar: el objetivo es forzar que esos cierres se hagan en la aplicacion de Parking.

Endpoint nuevo `GET /autorizacion-cierre-caja` (header `X-API-Key`), consumido desde
`ClienteParking::ConsultaCierreRealizado()`, que devuelve la entidad `AutorizacionCierre`
(`autorizado` + `mensaje`). `autorizado == true` significa "el cierre ya esta realizado, se
puede facturar".

El control se aplica en dos puntos, gobernados por la global nueva
`validadoCierreEstacionamiento` (que `ResetPOSAcumInternal()` resetea en cada ticket, asi que
se consulta una vez por ticket y no una vez por articulo):

- `IngIdParking()` (`OperPromosServ.cpp`): al entrar a la opcion de estacionamiento.
- `plu_()` (`PLU.CPP`): antes de vender, para cubrir el caso en que no se paso por la opcion.

**Ante un fallo de comunicacion con el endpoint se permite facturar igual (fail-open)**, para no
dejar la caja parada por una caida del servicio de parking, dejando registro con `WLog`. Es una
decision explicita: se asume que el control se puede evadir dejando el endpoint inaccesible, y a
cambio queda el rastro en el log.

### Correcciones sobre la primera version del parche

La logica original tenia las condiciones invertidas en los dos puntos de control:

1. **`PLU.CPP` bloqueaba la venta justo cuando el cierre SI estaba hecho.** La segunda rama
   (`else if (consuCierre != nullptr)`) solo se alcanzaba con `autorizado == true`, y mostraba
   "No se pudo Verficar el estado de cierre" antes de un `return`. En cambio, ante un fallo real
   de comunicacion (`consuCierre == nullptr`) no entraba a ninguna rama y seguia de largo sin
   avisar. Con `procesaParking` activo, eso bloqueaba toda venta normal.

2. **`OperPromosServ.cpp` tenia una tercera rama muerta.** `else if (consuCierre != nullptr)`
   nunca se alcanzaba, porque las dos anteriores ya cubrian ese caso; el fallo de comunicacion
   no mostraba nada ni abria el dialogo. Ademas marcaba `validadoCierreEstacionamiento = true`
   **tambien cuando el cierre no estaba hecho**, lo que salteaba el control de `plu_()` durante
   el resto del ticket.

Ambos se reescribieron con las mismas tres ramas explicitas (`nullptr` / `!autorizado` /
autorizado), y solo se marca `validadoCierreEstacionamiento` en la rama autorizada, para que al
hacer el cierre en la aplicacion de Parking se pueda reintentar sin cerrar el ticket. De paso:
se agrego el chequeo de `mensaje != nullptr` con un texto por defecto, el buffer del mensaje paso
de `char[50]` a `char[100]`, y `delete consuCierre` quedo en un punto alcanzable (en `PLU.CPP`
era inalcanzable por los `return` previos).

### Parche

**Archivo nuevo:**
- `LibEntidades/Alberdi/Parking/AutorizacionCierre.cs`: entidad de la respuesta del endpoint.

**Archivos modificados:**
- `LibEntidades/Alberdi/Parking/ClienteParking.cs`: `ConsultaCierreRealizado()`.
- `LibEntidades/LibEntidades.csproj`: entrada de compilacion del archivo nuevo.
- `SRC/Include/OPC.H`, `SRC/Functions/VARIAB.CPP`: global `validadoCierreEstacionamiento`.
- `SRC/Kernel/DUMP.CPP`: reset de la global en `ResetPOSAcumInternal()`.
- `SRC/Functions/OperPromosServ.cpp`, `SRC/Functions/PLU.CPP`: los dos puntos de control.

**Configuracion (NO incluida en este commit):** el parche necesita en `app.config` las claves
`ipapiparking` / `portapiparking` apuntando al servidor de parking y la clave nueva
`apikeyparking`. Se dejo `app.config` deliberadamente fuera del commit para no publicar la API
key en el repositorio, asi que hay que configurarlo en cada caja.

---

## 2026-08-18 - Carga manual de cupon Prisma: se quita la consulta de ultima operacion y se abre la autorizacion a cualquier cajero

### Contexto / sintoma

Dos cambios pedidos sobre la funcionalidad agregada el 2026-08-13 (carga manual de cupon
en las cajas de autocobro, `SRC/Forms/TarjOnlineTouch.h`):

1. **La consulta de ultima operacion es riesgosa.** El boton "Consultar Ultima Operacion"
   traia del Prisma Integrado los datos de la ultima transaccion aprobada (comando `ULT`) y
   precargaba el dialogo del cupon con ellos. Como el operador solo tiene que apretar
   Aceptar, resulta tentador confirmarla sin controlar que el cupon fisico corresponda
   realmente a esa operacion. Al no devolver el protocolo ni monto ni cuotas, no hay forma
   de validar automaticamente que sea la operacion correcta: el control es puramente visual
   y depende de que el operador lo haga.

2. **La autorizacion exigia un supervisor.** Se pedia codigo de un usuario con `nivel >= 3`
   en `CAJEROS.DBF`. Se pide que pueda autorizarla cualquier usuario/cajero dado de alta,
   ingresando su numero de cajero y su clave.

### Parche

**Modificacion 1 - se elimina la consulta de ultima operacion:**
- `SRC/Forms/TarjOnlineTouch.h`: se elimino el boton `btnConsultarUltima` (declaracion,
  `InitializeComponent` y handler `btnConsultarUltima_Click`). Queda unicamente
  `btnCargaManual`, que sigue oculto por defecto y solo se muestra cuando
  `otroMsg->ConError` en `btOk_Click`.
- `SRC/Forms/frmCuponManualPrisma.h`: se elimino el constructor precargado de 5 parametros
  (lote/cupon/autorizacion + digitos parciales de tarjeta) y el label `lblVerificar` que
  mostraba los digitos a confirmar; ambos quedaban sin uso. El dialogo arranca siempre con
  los 3 campos vacios, para que se tipeen leyendo el cupon fisico.
- No se toco `OperarTrxPrisma.ObtenerUltimaTrans()` en `TJOCommon/Prisma/`: sigue en uso
  desde `frmAdicPrisma.h`.

**Modificacion 2 - autoriza cualquier cajero, no solo un supervisor:**
- `SRC/Functions/CAJERO.CPP`, `SRC/Include/POS.H`: `AutorizaSupervisorPuntual()` pasa a
  llamarse `AutorizaUsuarioPuntual()` y se le quito la exigencia de `nivel >= 3`. Ahora
  valida solamente que el codigo exista en `CAJEROS.DBF` y que la clave coincida via
  `CheckPassword`. Se mantiene sin cambios el resto del comportamiento: no loguinea al
  usuario ni cambia el modo de la caja, limite de 3 intentos, y log de auditoria de cada
  intento (el prefijo paso de `AUTORIZ.SUPERV` a `AUTORIZ.USUARIO`).
- Igual que antes, un usuario con el campo `clave` vacio en `CAJEROS.DBF` autoriza sin que
  se le pida clave -- mismo criterio que usa el login normal de cajero (`superv()`).
- `SRC/Forms/frmIngCodSuperv.h`: textos en pantalla ("Autorizacion de Usuario", "Codigo de
  Cajero:"). El nombre del form y su archivo quedaron sin cambio para no tener que tocar
  `POS.VCPROJ` ni el `.resx`.
- La marca de trazabilidad del cupon pasa de `CARGA MANUAL - Superv: <nombre>` a
  `CARGA MANUAL - Usuario: <nombre>`.

Pendiente: compilar y validar en caja.

---

## 2026-08-13 - Promociones: control por accion ante reinicio de caja (saldocaja y servicios externos)

### Contexto / sintoma

El resguardo que evita reaplicar promociones tras un reinicio de caja (`PromoYaAplicada()`,
parche del 2026-08-06) trabajaba **por promocion**: si la promo ya tenia grabado su renglon
de descuento real (`tpremio == 3`) se salteaba entera, y si no, se re-ejecutaba entera.
Ese corte grueso dejaba dos agujeros:

1. **`saldocaja` sin descontar.** Al saltear la promo entera, `F_DescTotalIva2`
   (`DESC_TOTIVACC`) no volvia a correr y la global `acumSaldoPromo` -que es de proceso y se
   pierde en el reinicio- quedaba en 0. Al cerrar el ticket, `AlmacConsumo()` tomaba la rama
   `ActualizaConsumo()` en vez de `ActualizaConsumoCli()`, asi que el `saldocaja` del cliente
   NUNCA se descontaba en la BD aunque el ticket ya le hubiera dado el descuento.

2. **Doble llamada a servicios externos.** Solo `tpremio == 3` marcaba la promo como aplicada,
   pero TODAS las acciones con efecto externo (`VOUCHER_STOCK`, `VOUCHER_CUPON`, `VOUCHER_PROMO`,
   `VOUCHER_DESCTO`, `VOUCHER_PINST`, `VOUCHER_GENVOC`, `VOUCHER_ROTRO`, `VOUCHER_GENVOCSC`)
   graban `RegisterPrize(1, ...)`, que no cerraba la promo. Tras un reinicio se re-ejecutaban y
   disparaban una segunda llamada real al servidor OC, que vuelve a descontar stock.

Ademas, saltear la promo entera podia dejar sin ejecutar acciones que si correspondian: si el
reinicio caia justo despues del descuento, un voucher posterior de la misma promo no se
entregaba nunca.

### Decision

Se reemplaza el gate por-promocion por un gate **por accion**. Cada renglon `DPromo` que se
graba en `trans.dbf` lleva ahora el indice 1-based de la accion que lo genero, de modo que al
reanudar un ticket interrumpido se retoma exactamente en la accion donde quedo.

**No se cambio el formato de `trans.dbf`.** `trans.dbf` es un DBF real con un unico esquema de
44 columnas (`crStr`) compartido por los 41 tipos de registro, y los structs se serializan campo
por campo contra columnas nombradas. El indice de accion se mapeo a `que_anula`, una columna que
ya existia y que los renglones `func=26` no usaban. Los tickets pendientes grabados por la
version anterior la leen en blanco (`atoi("") == 0`), que es justamente el valor reservado para
"sin indice de accion": esas promos caen al comportamiento viejo (`legacy`), sin crash ni
regresion. Agregar una columna nueva a `crStr` SI hubiera roto: `trDecode` hace `AbnormalEnd`
si un `Get()` falla sobre un `trans.dbf` viejo.

Sobre la reconstruccion de `acumSaldoPromo`: `F_DescTotalIva2()` **asigna** la variable (y la
pone en 0 antes), no la acumula. O sea que vale el ultimo descuento aplicado, no la suma de
todos. La reconstruccion respeta esa semantica (last-writer-wins); sumarlos habria descontado
de mas si un ticket tuviera dos promos de saldocaja.

La marca de "esta accion toca saldocaja" se detecta buscando `DESC_TOTIVACC` en el texto crudo
de la accion, no por `MarcaCli`: hay promos con `MarcaCli > 0` que no tocan `saldocaja`.

### Parche

**`SRC/Include/FUNCS.H`**
- Campo `accionSeq` al final de `struct DPromo_` (157 -> 161 bytes, sigue holgado bajo los 180
  que fuerza `fijo_`) y entrada `{ SZ_INT, 'I', "que_anula" }` al final de `xxDDPromo`. El orden
  struct <-> tabla tiene que coincidir: `trEncode` avanza con `p += xf->ancho`.

**`SRC/Include/promo.h`**
- `PromoDef::accionesSaldoCajaMask` (bitmask, hasta 32 acciones) + `AccionUsaSaldoCaja(idx)` y
  `ActionCount()`. Prototipo de `ReconstruirAcumSaldoPromo()`.

**`SRC/Functions/PROMOS.cpp`**
- `PromoAplicadaInfo` ahora guarda el detalle por accion (`AccionAplicadaInfo`) y una marca
  `legacy` para tickets de la version anterior.
- `PromoYaAplicada()` se reemplaza por `AccionYaAplicada(codPromo, seq)` (corte fino) y
  `PromoTotalmenteAplicada(promo)` (corte grueso: solo saltea la promo si TODAS sus acciones
  quedaron grabadas). Los 4 call sites de `CalcularPromosAntesMP()`, `AplicarPromociones()` y
  los dos loops de `ApliPromoCobra()` pasan a usar el corte grueso.
- `PromoDef::ApplyAction()` saltea individualmente las acciones ya grabadas y sella
  `accionActualSeq` antes de cada `action->Run()`.
- `RegisterPrize()` graba `dp.accionSeq`. OJO: `dp` no se memsetea, todo campo nuevo hay que
  inicializarlo a mano ahi.
- `ProcPromo()` asienta la accion concreta de cada renglon, tanto en el reproceso de arranque
  (`fwrite=0`) como en vivo (`fwrite=1`).
- `PromoDef::AddAction()` prende el bit de saldocaja cuando la accion invoca `DESC_TOTIVACC`.
- Nuevas `BuscaPromoDef()` y `ReconstruirAcumSaldoPromo()`.
- **Hardening:** el constructor de `PromoDef` no inicializaba `filterResult`, y `ApplyAction()`
  lo dereferencia sin chequear. `AplicarPromociones()` nunca llama a `Evaluate()`: depende de que
  `CalcularPromosAntesMP()` haya corrido antes en el mismo proceso. Se inicializa a `NULL` y se
  agrega la guarda, para no leer memoria indeterminada.

**`SRC/Kernel/DUMP.CPP`**
- `InitDump()` llama `ReconstruirAcumSaldoPromo()` despues del loop de reproceso de `trans.dbf`.
  El orden es correcto: en `KRNLTBL.CPP` `InitPromos` (que carga las definiciones) corre antes
  que `InitDump`.

### Pendiente / fuera de alcance

- `TRAER_PREMIOSTOCK` / `F_TraeStockPremio` descuenta stock en el servidor y no llama a
  `RegisterPrize` en ningun camino, asi que no deja rastro: el gate por accion solo lo cubre
  cuando esta anidado dentro de una accion que si graba. Cerrarlo requiere memoizar la respuesta
  del servidor para devolverla en el replay.
- `F_TraeStockPremio` y `F_VoucherC2` no cortan por `soloSimular`: le pasan el flag al servidor,
  asi que cada ticket abre el socket dos veces (simula=1 y simula=0). Preexistente.
- Ventana no atomica residual: si el corte cae entre la llamada al servidor y el `RegisterPrize`
  de esa misma accion, la accion se repite. `VOUCHER_DESCTO` es el mas expuesto (genera el premio
  antes de abrir el modal de ingreso de documento).
- `mpago_2()` / `mpago_3()` llaman `AplicarPromociones()` sin pasar nunca por
  `CalcularPromosAntesMP()` y no tienen el resguardo `if(!promosHechas){ promosCalc = false; }`
  que si tiene `mpago_()`. La guarda de `filterResult` evita el comportamiento indefinido, pero
  el flujo en si queda por revisar.

---

## 2026-08-13 - TarjOnlineTouch (autocobro): carga manual de cupon Prisma cuando no llega respuesta de aprobacion

### Contexto / sintoma

En las cajas de autocobro, las operaciones con tarjeta de credito por Prisma Integrado
(no PrismaECR) a veces quedan aprobadas del lado del equipo pero la respuesta no vuelve
por el protocolo serie (comunicacion), dejando el ticket a medias. Hasta ahora la unica
salida era anular el ticket y recargar el cupon a mano en otra caja.

### Decision

Se agregan dos alternativas, habilitadas SOLO cuando falla la comunicacion con el Prisma
(no ante un rechazo real de la operacion) y gateadas por autorizacion puntual de un
supervisor (mismo mecanismo de CAJEROS.DBF + clave que usa `superv()`, pero sin loguinear
al supervisor ni cambiar el modo de la caja):

1. **Carga manual**: el supervisor autoriza y carga a mano lote/cupon/autorizacion.
2. **Consultar ultima operacion**: se consulta al Prisma Integrado (comando ULT) la ultima
   transaccion aprobada y, si el supervisor confirma que corresponde a la tarjeta usada
   (el protocolo no informa monto ni cuotas en esta consulta, solo puede compararse contra
   los ultimos 4 / primeros 6 digitos de la tarjeta), se usa para completar el cupon.

Cada intento de autorizacion (exito, clave invalida, cancelado, intentos agotados) queda
registrado en el log via `WLog`. Maximo 3 intentos antes de cancelar el pedido. El cupon
resultante queda marcado en su mensaje de respuesta como carga manual o consulta, junto
con el nombre del supervisor que autorizo, para poder diferenciarlo despues de una
aprobacion automatica normal.

### Parche

**Archivos nuevos:**
- `SRC/Forms/frmIngCodSuperv.h/.cpp/.resx`: dialogo touch para pedir el codigo de supervisor.
- `SRC/Forms/frmCuponManualPrisma.h/.cpp/.resx`: dialogo touch de 3 campos (lote/cupon/
  autorizacion), con constructor vacio (carga manual) y constructor precargado (consulta).

**Archivos modificados:**
- `SRC/Include/POS.H`, `SRC/Functions/CAJERO.CPP`: nueva funcion
  `AutorizaSupervisorPuntual()`, variante de un solo uso de `superv()` (codigo + nivel>=3 +
  clave via `CheckPassword`), con log de auditoria y limite de 3 intentos.
- `SRC/Forms/TarjOnlineTouch.h`: se quito el scaffold muerto `AcceptSupervisorCode`/
  `DoSupervCode` (estaba atado al lector de codigo de barras SERIE via `ScannerRedirectedFunc`,
  que no aplica en autocobro porque el lector ahi es USB/teclado). Se agregaron los botones
  `btnCargaManual` y `btnConsultarUltima` (ocultos por defecto, visibles solo cuando
  `otroMsg->ConError` en `btOk_Click`) y sus handlers.
- `POS.VCPROJ`: entradas de los 2 forms nuevos.

Pendiente: compilar y validar en el escenario real (Prisma Integrado aprueba sin devolver
respuesta) antes de dar el tema por cerrado.

---

## 2026-08-10 - TicketSync: eliminar envío inmediato al cerrar el ticket, sincronizar solo desde SyncWorker

### Contexto / síntoma

Diagnóstico de la sesión del 2026-08-08: tickets fiscales duplicados en la base del
webapi. Tres causas identificadas en `LibEntidades/Alberdi/`: (1) `MarcaSincronizadoPorSeq()`
buscaba el ticket recién enviado entre los 200 pendientes más antiguos
(`ObtenerPendientes(200)`) y con backlog >200 nunca lo encontraba, dejándolo sin marcar
`SINCRONIZADO`; (2) un timeout de red no prueba que el servidor no haya procesado el POST;
(3) carrera entre el envío inmediato al cerrar el ticket
(`ClienteComprobante.PostComprobante`) y el reintento en background (`SyncWorker`), sin
ningún "claim" de fila entre ambos caminos.

### Decisión

En vez de parchear las dos causas de forma incremental (marcar sincronizado por seq de
forma directa + un estado transitorio tipo ENVIANDO), se optó por una simplificación de
raíz: suprimir el intento de envío síncrono en el cierre del ticket y dejar que solo
el `SyncWorker` en background envíe al webapi. `SyncWorker.ProcesarLote()` corre en un
único hilo secuencial (sin reentrancia) y marca `SINCRONIZADO` por `Id` directo del lote
que ya tiene en mano, no repite el patrón de búsqueda de `MarcaSincronizadoPorSeq()`.
Esto elimina las causas #1 y #3 directamente, no solo las mitiga: ya no hay dos caminos que
puedan enviar el mismo `seq`. La causa #2 (timeouts ambiguos) sigue viva dentro del propio
`SyncWorker`, pero de fondo requiere idempotencia del lado del webapi, fuera del alcance de
este cambio.

### Parche

**Archivo:** `LibEntidades/Alberdi/ClienteComprobante.cs`

`PostComprobante()` ahora solo inserta el comprobante en el buffer SQLite local
(`_syncRepo.InsertarPendiente`) y retorna `true`. Se eliminó el bloque de envío
inmediato (intento HTTP con hasta 2 reintentos y timeout de 3s cada uno) y el helper
`MarcaSincronizadoPorSeq()`, que quedaba sin uso. El único llamador
(`SRC/Kernel/DUMP.CPP:3177`) solo usaba el valor de retorno booleano, que ya era siempre
`true` en la implementación anterior; no cambia su comportamiento visible.

### Nota

Efecto colateral esperado: el cierre de ticket deja de bloquear la caja esperando red
(antes hasta ~6s en el peor caso de 2 reintentos con timeout). A cambio, en el caso feliz
el ticket ya no llega "casi inmediato" al webapi -- ahora depende del próximo ciclo del
`SyncWorker` (cada 30s, lotes de 50). Implementado el 2026-08-10, sin compilar ni validar
todavía.

---


## 2026-08-06 - ApliPromoCobra() sin reguardo de reintento (doble descuento al reenviar a caja cobradora)

### Contexto / síntoma

Pendiente anotado en la entrada del 2026-07-31 (`ApliPromoCobra()`, usada al enviar el
ticket a "caja cobradora" vía `EnviarACobradora()`, `MPAGO.CPP:1269`). Al revisarlo se
encontró además que la rama `#ifdef FACTSQL` de `EnviarACobradora()` **ya no es código
muerto**: `POS.VCPROJ` tiene `FACTSQL` definido en la configuración `Release|Win32` (y
`WFACT` en `Debug|Win32`), a diferencia de lo verificado el 2026-06-18. El cambio data del
2026-07-30, cuando se tocó el `.vcproj` a mano para la implementación de SmartPoint.

### Diagnóstico

`ApliPromoCobra()` (`PROMOS.cpp:590-663`) es una segunda pasada de aplicación de promos
(filtra solo las que no dependen de un medio de pago o tarjeta específico), independiente
del flujo normal (`CalcularPromosAntesMP`/`AplicarPromociones`). A diferencia de esas dos:

- Fuerza `promosCalc = false` en cada entrada, y las líneas que marcarían "ya terminé"
  (`promosCalc = true`, `promosAplicadas = true`, `promosHechas = true`, `WriteCmos(...)`)
  están comentadas desde antes de esta sesión. No había ningún resguardo contra
  reprocesar las mismas promos.
- `EnviarACobradora()` llama `ApliPromoCobra()` y, si el envío falla, borra de
  `trans.dbf` los renglones `DPromo` (`func=26`, auditoría) pero no los renglones de
  descuento ya escritos (`func=4`, negativos, grabados por `CommonDescto()` dentro de
  `ApliPromoCobra()`). Si el cajero reintenta el envío, `ApliPromoCobra()` vuelve a
  aplicar las mismas promos sin ningún chequeo, apilando un `func=4` nuevo sobre el que
  quedó del intento fallido: descuento duplicado real, independiente del reinicio de caja.

### Parche

**Archivo:** `SRC/Functions/PROMOS.cpp`

Se reusó el mecanismo ya validado en la entrada anterior: se agregó
`if(PromoYaAplicada(promo->CodPromo)) continue;` al principio de los dos loops de
`ApliPromoCobra()` (fase de simulación y fase de aplicación real), igual que en
`CalcularPromosAntesMP()`/`AplicarPromociones()`. Como `tablaPromosAplicadas` vive en
memoria durante todo el ticket (se vacía recién en `ResetPOSAcumInternal()`, al cerrar el
ticket) y se llena desde el único funnel `ProcPromo()` sin importar qué código disparó la
promo, un reintento de `EnviarACobradora()` ahora salta las promos cuya acción de
descuento/entrega ya quedó confirmada (`premio==3`) en el intento anterior, aunque
`trans.dbf` ya no tenga el renglón `DPromo` correspondiente (se borró en el cleanup del
intento fallido).

No se tocaron los flags legacy comentados (`promosCalc`/`promosAplicadas`/`promosHechas`
dentro de esta función): son del mecanismo viejo, ya superado, y reactivarlos podría
interferir con el flujo normal de pago que también los usa.

### Nota

Queda sin resolver, aparte, la asimetría del cleanup en el catch de `EnviarACobradora()`
(borra `func=26` pero no `func=4` tras un envío fallido) — con este parche deja de causar
descuento duplicado, pero el renglón de descuento que queda en `trans.dbf` sin su
`DPromo` de auditoría sigue siendo una inconsistencia de trazabilidad menor. No evaluado
en esta sesión.

---

## 2026-08-06 - Descuento de promo faltante tras reinicio a mitad de una promo con varias acciones (secuela del fix de 2026-07-31)

### Contexto / síntoma

Confirmado el límite conocido que había quedado documentado como pendiente en la entrada
del 2026-07-31: se compararon dos tickets reales con los mismos artículos en `trans.dbf`
(uno cobrado en flujo normal, otro simulando un reinicio de caja a mitad de ticket). En el
ticket con reinicio, la promo 17 (20% desc.) no se aplicó, cobrando de más ese ticket.

### Diagnóstico

`PromoDef::ApplyAction()` (`PROMOS.cpp:1080`) ejecuta las acciones de una promo en
secuencia (`actionExps`). La promo 17 tiene dos: un mensaje informativo (`F_Mensaje` ->
`RegisterPrize(2,...)`, graba un renglón `DPromo` con datos de leyenda) y el descuento real
(`CommonDescto` -> `ProcPlu` + `RegisterPrize(3,...)`, graba el renglón `func=4` negativo más
un renglón `DPromo` de confirmación). El reinicio de caja se produjo justo entre esas dos
acciones: el renglón informativo ya estaba en `trans.dbf`, el del descuento no.

`ProcPromo()` marcaba `infoAplic->aplicado = true` en `tablaPromosAplicadas` con **cualquier**
renglón `DPromo` que procesara, sin distinguir de qué acción provenía. Al reanudar el
ticket, `AplicarPromociones()` encontraba la promo 17 ya presente en la tabla (por el
mensaje) y saltea la promo entera (`PROMOS.cpp:377`), incluida la acción del descuento que
nunca se había llegado a ejecutar.

### Parche

**Archivo:** `SRC/Functions/PROMOS.cpp`

- Se agregó `PromoYaAplicada(codPromo)`, que solo devuelve `true` cuando la entrada de la
  tabla tiene `aplicado == true` (antes, `CalcularPromosAntesMP()` y `AplicarPromociones()`
  usaban directamente `BuscaPromoAplicada(...) != NULL`, que da `true` con solo *existir* la
  entrada, sin importar qué acción la creó).
- `ProcPromo()` ahora solo pone `infoAplic->aplicado = true` cuando el renglón `DPromo` es
  el de confirmación de la acción real (`promo->tpremio == 3`, el mismo criterio que usa
  `RegisterPrize(3,...)` tras un `ProcPlu` real en `CommonDescto` y en las demás acciones
  de entrega de premio). Un renglón informativo (`premio` 1 o 2) actualiza el resto de la
  entrada (`montoAplicado`, `descarga`) pero no cierra la promo.
- `CalcularPromosAntesMP()` y `AplicarPromociones()` pasaron a llamar `PromoYaAplicada()`
  en vez de `BuscaPromoAplicada() != NULL`.

### Nota

Con este cambio, si el reinicio interrumpe una promo entre su acción informativa y su
acción de descuento, al reanudar se vuelve a ejecutar la promo completa desde el principio
(`ApplyAction()` no retoma desde la acción pendiente, arranca de nuevo). Esto puede
duplicar el renglón informativo (mensaje/leyenda) en `trans.dbf`, pero no duplica plata: la
acción de descuento/entrega real recién se marca aplicada cuando efectivamente se graba.
Tradeoff aceptado conscientemente (duplicar un renglón cosmético es preferible a perder un
descuento que correspondía). Ver debajo la entrada siguiente: el mismo dia se
resolvio tambien lo pendiente de `ApliPromoCobra()`.

---

## 2026-07-31 - Doble descuento de promociones al reiniciar la caja con ticket pendiente

### Contexto / síntoma

Ocasionalmente, al reiniciar la caja con un ticket sin cerrar, las promociones que ya se
habían aplicado (renglones de descuento `func=4` + registro `DPromo` grabados en
`trans.dbf`) se aplicaban una segunda vez al reanudar el ticket, duplicando el descuento.

### Diagnóstico

Las promociones se manejan en dos fases, cada una con su flag de control (`promosCalc`,
`promosHechas`, `SRC/Functions/PROMOS.cpp`) persistido en `cmos.dat`:

- **Simular** (`CalcularPromosAntesMP`, `PROMOS.cpp:252-308`): no escribe `trans.dbf`, solo
  actualiza el total en memoria.
- **Aplicar** (`AplicarPromociones`, `PROMOS.cpp:325-378`): por cada promo que corresponde,
  escribe en `trans.dbf` el renglón de descuento (`func=4`, vía `CommonDescto` en
  `Plugin.cpp`) y el registro `DPromo` de auditoría. Recién después de terminar de
  recorrer todas las promos se marcaba `promosHechas=true` y se persistía con
  `WriteCmos(PROMOSHECHAS)`.

Si la caja se reiniciaba justo después de grabar una o más promos pero antes de terminar
el resto del ticket, `trans.dbf` quedaba con esos renglones ya escritos, pero `cmos.dat`
seguía diciendo `promosHechas=false`. Al reanudar el ticket, el POS volvía a calcular y
aplicar todas las promos del ticket, duplicando las que ya estaban grabadas.

### Parche

**Archivos:** `SRC/Functions/PROMOS.cpp`, `SRC/Include/promo.h`, `SRC/Kernel/DUMP.CPP`

Se reemplazó el flag único por ticket (`promosHechas`) como mecanismo de bloqueo por una
**tabla en memoria de promociones ya aplicadas** (`tablaPromosAplicadas`, con `codPromo`,
`montoAplicado`, `descarga`, `aplicado`), para no depender de un booleano todo-o-nada ni
tener que re-escanear `trans.dbf` en cada intento:

- `ProcPromo()` (único punto por el que pasa todo renglón `DPromo`, tanto al reprocesar
  el ticket pendiente al iniciar la caja como al aplicarse en vivo) llena/actualiza la tabla.
- `CalcularPromosAntesMP()` y `AplicarPromociones()` consultan la tabla (`BuscaPromoAplicada`)
  y saltean cualquier promo que ya figure aplicada, en vez de recalcularla o reescribirla.
- `ResetPOSAcumInternal()` (`DUMP.CPP`) vacía la tabla al cerrar cada ticket
  (`LimpiarPromosAplicadas()`), junto con el reset existente de `promosCalc`/`promosHechas`.

### Nota

Límite conocido, no cerrado por este parche: si una misma promo dispara varias acciones
(`PromoDef::ApplyAction`, `PROMOS.cpp:1012-1079`) y la caja se reinicia a mitad de esas
acciones (no entre dos promos distintas), la tabla marca la promo como aplicada con la
primera acción ya escrita y no reintenta las que faltan. Caso más angosto que el
reportado (reinicio entre dos promos distintas), pendiente si llega a observarse en
producción.

También se detectó, sin corregir, que `ApliPromoCobra()` (`PROMOS.cpp:502-575`, usada al
enviar el ticket a "caja cobradora") tiene deshabilitadas (comentadas) sus propias líneas
de guardia: recalcula y reaplica descuentos reales sin ningún resguardo cada vez que se
llama, incluso en un reintento normal tras un envío fallido. Queda pendiente como parche
aparte.

## 2026-07-29 - Corrección: ID de pedido Ecommerce/PedidosYa truncado en trans.dbf (ppuntual)

### Contexto / síntoma

`NumPedEcommerce` (número de pedido de Ecommerce o PedidosYa) se había ampliado
recientemente a `long long` para admitir IDs de PedidosYa que superan el rango de un
`long` de 32 bits (p. ej. 2216280879, mayor a `LONG_MAX` = 2147483647). El voucher impreso
mostraba el número correcto, pero en `trans.dbf` el dato quedaba mal.

### Diagnóstico

`trans.dbf` se serializa en `SRC/Kernel/DUMP.CPP` (`trEncode`/`trDecode`) recorriendo cada
struct de volcado byte a byte según la tabla `dDbf_` de `SRC/Include/FUNCS.H` (ancho fijo por
campo: `SZ_ULONG` = 4 bytes tipo `'L'`, `SZ_LLONG` = 8 bytes tipo `'X'`). El ensanche de
`NumPedEcommerce` se había aplicado a la variable global y al struct de pago (`DDmpag_.nticket`,
ya `long long` / `SZ_LLONG`), pero no al struct de la línea de ticket que efectivamente se graba
en `trans.dbf` por artículo:

- `DDplu_.ppuntual` y `DDNcItem_.ppuntual` (`FUNCS.H`) seguían declarados `long` (32 bits, con
  signo), y las tablas `xxDDplu`/`xxDDNcItem` seguían mapeando ese campo como
  `{ SZ_ULONG, 'L', "fecha_z"}`.
- En `PLU.CPP:879`, `dplu.ppuntual = NumPedEcommerce;` truncaba el valor de 64 bits a 32 bits
  con signo. Para un ID como 2216280879 (entra en 32 bits sin signo pero supera `LONG_MAX`), el
  valor quedaba **negativo** en memoria.
- Eso rompía además el chequeo `if (p->ppuntual > 0)` en `PLU.CPP:1250`, que se salteaba
  silenciosamente para estos IDs grandes.
- Al releer el registro (`trDecode`, `DUMP.CPP`), el caso `'L'` usa `atol()`, que en MSVC
  satura en `LONG_MAX` ante overflow en vez de dar la vuelta como bits: otra vía de pérdida
  de dato al reprocesar/reimprimir.

La columna física `FECHA_Z` de `trans.dbf` es numérica de ancho 10 (verificado leyendo el
header del DBF), suficiente para IDs de hasta 10 dígitos sin tocar el esquema.

### Parche

**Archivo:** `SRC/Include/FUNCS.H`

- `DDplu_.ppuntual`: `long` -> `long long` (línea 675).
- `xxDDplu["fecha_z"]`: `{ SZ_ULONG, 'L', "fecha_z"}` -> `{ SZ_LLONG, 'X', "fecha_z"}` (línea 707).
- `DDNcItem_.ppuntual`: `long` -> `long long` (línea 743).
- `xxDDNcItem["fecha_z"]`: `{ SZ_ULONG, 'L', "fecha_z"}` -> `{ SZ_LLONG, 'X', "fecha_z"}` (línea 775).

Todo el bloque de structs está bajo `#pragma pack(1)`, así que el cambio de tamaño no
introduce padding y el recorrido posicional por bytes de `trEncode`/`trDecode` sigue
sincronizado. Con esto queda igualado al tratamiento que ya tenía `DDmpag_.nticket`. No hizo
falta tocar `PLU.CPP` ni el ancho de la columna `FECHA_Z`.

### Nota

Durante la edición se detectaron y repararon 7 acentos de `FUNCS.H` que ya estaban
corrompidos a UTF-8 (mismo patrón de la corrección del 2026-06-19), sin relación con este
fix.

### Verificación

1. Compilar `pos` (Release|Win32).
2. Cargar un pedido de PedidosYa con ID > 2147483647 (p. ej. 2216280879) y confirmar que
   `trans.dbf` graba el número completo y correcto en el campo `fecha_z` del renglón del
   artículo.
3. Confirmar que el voucher sigue mostrando el número correcto (no debería cambiar).
4. Si existe flujo de Nota de Crédito con pedido de ecommerce, confirmar también ahí.

---

## 2026-06-19 - Recuperacion de codificacion: acentos/enie corrompidos a UTF-8

### Contexto / sintoma

Los archivos editados el 2026-06-18 (SRC/Functions/PLU.CPP, MainForm.h,
SRC/Kernel/POS.CPP, SRC/Kernel/DUMP.CPP) habian quedado guardados en UTF-8 en lugar de la codificacion
original del proyecto (Windows-1252 / ANSI, VS2008). Cada caracter acentuado y la enie
del texto en castellano preexistente (comentarios y cadenas) se convirtio en el caracter
de reemplazo U+FFFD, perdiendo el original. La reescritura afecto el archivo completo, no
solo las lineas editadas. POS.VCPROJ no se vio afectado (sin acentos).

### Causa

Las herramientas de edicion leyeron y guardaron los fuentes como UTF-8. Los bytes ANSI de
los acentos no son UTF-8 valido, asi que se sustituyeron por el caracter de reemplazo al
decodificar; el caracter original se perdio (no reversible re-convirtiendo).

### Recuperacion

- Se uso C:\pos (copia mas antigua, ANSI, sin estos fixes) SOLO como referencia de que
  palabra acentuada correspondia a cada caracter perdido (ambiguedades resueltas por
  contexto contra esa copia).
- Se restauro cada caracter a su letra correcta y se regrabaron los tres archivos en
  Windows-1252 sin BOM, dejando intactos los fixes de codigo y el resto del contenido.
- Verificacion: 0 caracteres de reemplazo, 0 secuencias UTF-8, y el conteo de bytes altos
  coincide con los originales de C:\pos (PLU=4, MainForm=17, POS=6, DUMP=18 mas 1 corregido a mano por el usuario).

### Nota para futuras ediciones

Estos fuentes deben editarse y guardarse en Windows-1252 ANSI, no en UTF-8, para no
reintroducir el problema. Este CHANGELOG.md tambien se paso a Windows-1252.

---

## 2026-06-18 - Robustez al reprocesar TRANS.DBF: descripción de artículo ausente

Mejora que complementa el fix de la lectura fuera de rango en `PrintPlu`/`PrintNcPlu`.

### Descripción de respaldo si el artículo no existe en el `mplu` local

**Archivo:** `SRC/Functions/PLU.CPP` (`PrintPlu` y `PrintNcPlu`).

Antes se hacía `dbplu.Seek(...)` sin verificar el resultado y luego `Get("des", usades)`.
Si el código no existía localmente, `usades` quedaba vacío (o basura). Ahora:

```c
if(dbplu.Seek(padl(p->cod, 6)))
    dbplu.Get("des", usades);
else
    sprintf(usades, "ARTICULO %ld (no encontrado)", p->cod);
```

Así la línea se reimprime con una descripción válida y no se opera sobre un buffer vacío.

### Descartado: filtro por número de caja al reprocesar

Se evaluó descartar en `ReprocActualTran`/`PrintActualTran` los registros de `trans.dbf` cuyo
campo `caja` no coincidiera con la caja local. **Se revirtió**: el número de caja de un POS puede
cambiarse por configuración, por lo que un `trans.dbf` con registros bajo un número anterior
**sigue siendo de esta misma máquina** y debe recuperarse. Filtrar por caja descartaría tickets
pendientes legítimos. No es un discriminante válido.

---

## 2026-06-18 - Crash al reprocesar ticket pendiente (lectura fuera de rango en PrintPlu/PrintNcPlu)

### Contexto / síntoma

Crash intermitente al iniciar el POS **solo cuando hay un ticket abierto** en `bin\trans.dbf`
(uno o más registros `func=4` = `DPlu`, línea de artículo). Sin `func=4` no ocurre. En
depuración aparecían además first-chance `0xC0000008` (invalid handle) y, al continuar,
a veces arrancaba; la caída dura es una violación de acceso (`0xC0000005`) intermitente.

### Causa raíz

En `PrintPlu` (y su gemela `PrintNcPlu`), al reimprimir cada línea de artículo:

```c
dbplu.Get("des", usades);     // usades = "char *usades = new char[100]" (global)
Trim(usades);
#ifndef FACTSQL               // FACTSQL NO está definido en este build -> el bloque SÍ compila
char *pTemp = usades + strlen(usades) - 6;
if(_stricmp(pTemp, "x 1 Un") == 0 || _stricmp(pTemp, "x 1 Kg") == 0) *pTemp = 0;
#endif
```

Si `strlen(usades) < 6`, `usades + strlen(usades) - 6` apunta **antes** del buffer y el
`_stricmp` lee (y eventualmente `*pTemp = 0` escribe) fuera de rango ? violación de acceso /
corrupción de heap, **intermitente** según el layout de memoria. Se da cuando la descripción
tiene =5 caracteres (p. ej. "Pan", "Sal") o cuando el artículo **no existe en el `mplu` local**
(`dbplu.Seek` falla ? `Get` devuelve blancos ? `Trim` deja cadena vacía). Esto último es
típico al reprocesar un `trans.dbf` con códigos de **otra caja** (en el caso observado, el
`trans.dbf` tenía registros de caja 3 y 4 en un POS configurado como caja 1).

Solo se ejecuta para líneas `func=4` (`PrintPlu`/`PrintNcPlu`), lo que explica por qué el
crash aparece únicamente con un ticket abierto pendiente.

### Cambio

**Archivo:** `SRC/Functions/PLU.CPP` (`PrintPlu` y `PrintNcPlu`).

- Se calcula `size_t lenDes = strlen(usades)` y el recorte del sufijo `"x 1 Un"`/`"x 1 Kg"`
  solo se hace **si `lenDes >= 6`**, evitando el acceso antes del buffer.

### Notas

- Si el artículo no existe en el `mplu` local, ahora **no crashea** pero la línea se reimprime
  con descripción vacía; mejorar el manejo de `dbplu.Seek` fallido (descripción de respaldo)
  queda como mejora futura.
- Relacionado: revisar por qué `trans.dbf` contenía transacciones de otras cajas (ver entrada
  de captura de excepciones y la sugerencia de validar la caja al reprocesar).

---

## 2026-06-18 - Captura de excepciones no controladas (diagnóstico de crash aleatorio)

### Contexto

Crash intermitente al iniciar el POS cuando hay un ticket pendiente en `bin\trans.dbf`
(ruta "Recuperando ticket pendiente, desde corte de corriente" ? `ReprintDump`). El
`crash.dmp` no se actualizaba (entrada vieja de 2011): el `try/catch(Exception)` de `main`
solo cubre el hilo principal, por lo que las caídas en **hilos de fondo** (tareas `fork`,
eventos `SerialPort.DataReceived`) o las **violaciones de acceso nativas** no quedaban
registradas. El error era, en la práctica, "mudo".

### Cambio

**Archivo:** `SRC/Kernel/POS.CPP` (función `main`, bloque `POSXP`).

- Se agregó la clase `CrashLogger` y se registran, al inicio de `main` (antes de `pos_main`):
  - `AppDomain::CurrentDomain->UnhandledException` — captura excepciones no controladas de
    **cualquier hilo** justo antes de terminar el proceso (en .NET 2.0 también recibe las
    violaciones de acceso nativas como excepción administrada).
  - `Application::ThreadException` — captura excepciones del lazo de mensajes de la UI.
- Ambos vuelcan `Message` + `StackTrace` (e inner exceptions) a `crash.dmp`, con el mismo
  formato que ya usaba `main`, e indicando el origen y si el proceso va a terminar.

### Notas

- Es un parche **de diagnóstico** (no corrige la causa): sirve para que la próxima caída
  aleatoria registre el stack real y el hilo culpable, y así confirmar si la causa es la
  concurrencia durante el reproceso de `trans.dbf` (tareas `fork`/eventos serie vs. manejador
  DBF no thread-safe) o datos de transacciones ajenas (en el caso observado, `trans.dbf` tenía
  registros de caja 3 y 4 en un POS configurado como caja 1).
- `Application::ThreadException` enganchado implica que una excepción en el hilo de UI se
  **registra y la app continúa** (en lugar del diálogo por defecto). Es intencional para no
  perder el evento; revisar `crash.dmp` tras cada incidente.

---

## 2026-06-18 - Build independiente de unidad (compilar fuera de C:\pos)

### Contexto

`POS.VCPROJ` tenía rutas de salida **absolutas** que ataban la compilación a `C:\pos`:

- `OutputDirectory="c:\pos\bin"` (Debug y Release)
- `IntermediateDirectory="c:\TEMP"` (Debug) / `"c:\temp"` (Release)

Esto impedía compilar desde otra unidad (p. ej. `Z:\pos`).

### Cambio

**Archivo:** `POS.VCPROJ` (ambas configuraciones, Debug|Win32 y Release|Win32).

- `OutputDirectory` ? `.\bin`
- `IntermediateDirectory` ? `.\temp`

Rutas **relativas al directorio del proyecto**, consistentes con el resto del `.vcproj`
(que ya usaba `.\BIN`, `.\TEMP`, `.\src\include`). En Windows `.\temp` coincide con las
rutas por-herramienta existentes (`ObjectFile=".\TEMP\"`, `PrecompiledHeaderFile=".\TEMP\pos.pch"`,
etc.) por insensibilidad a mayúsculas. Ahora el proyecto compila desde cualquier unidad.

### Notas

- Los `.csproj` dependientes (`Controles`, `TJOCommon`, `TransSql`, `LibEntidades`) ya usaban
  rutas relativas; las referencias de proyecto en el `.vcproj` también (`.\Controles\...`).
- El `.user` del usuario actual (`POS.vcproj.ALBERDI.joser.user`) usa `WorkingDirectory="$(OutDir)"`,
  por lo que la depuración (F5) también es independiente de unidad. Otros `.user` de otras
  máquinas/usuarios aún tienen `WorkingDirectory="c:\pos\bin"` (solo afecta correr/depurar en
  ESAS máquinas, no la compilación).
- Rutas de **datos en runtime** (p. ej. `pos\\mplu.dbf`, y `c:\\command.com` en `SYNC.CPP`) NO
  se modificaron: son ajenas a la compilación y se resuelven relativas al directorio de trabajo
  del ejecutable.

---

## 2026-06-18 - Corrección de precio unitario erróneo ($1.00) en artículo pesable

### Contexto / síntoma

En producción se reportó que, al **pesar un artículo en la balanza y luego teclear su
código interno**, el ticket fiscal salía con **precio unitario $1,00** y una **cantidad
inflada** (p. ej. `734.230000 Kg x $ 1.00`), aunque el **total cobrado era correcto**.

- Caja afectada: Caja 3. Ticket de ejemplo: 165865 (artículo 8606 "Tomate Perita").
- El mismo artículo, en la misma caja y el mismo día, se facturó **correctamente** minutos
  antes y después (`0.245012 Kg x $ 1578.90`).
- No se había recibido un `mplu.dbf` nuevo en esa franja y la configuración no se tocó.

### Diagnóstico (resumen)

No es un problema de datos, de índice `.idx` ni de configuración: es una **condición de
carrera sobre buffers/variables globales** entre el hilo principal del POS (registración
`pesar_plu` ? `plu_`) y el **evento serial de la balanza `spBalan_DataReceived`**, que
.NET ejecuta en un **hilo de fondo** (`SerialDataReceived`).

`plu_` leía el precio del artículo en el **buffer global `msg`** y lo parseaba un instante
después (`dbplu.Get(..., msg)` ? `BDecimal::Parse(msg)`). Si una trama de peso de la balanza
llegaba en esa ventana, sobrescribía `msg` (visible en el `BOOT.LOG` como valores "1.000"
intercalados que reemplazaban las líneas de log esperadas), y `basePrec` terminaba valiendo
$1,00. Como la cantidad se deriva de `monto / basePrec`, salía cantidad enorme y unitario $1,00;
el total se mantenía bien porque proviene del monto pre-calculado (`ForcePrice`).

### Parche 1 (puntual) - Buffer local para el precio en `plu_`

**Archivo:** `SRC/Functions/PLU.CPP` (función `plu_`, bloque de determinación de precio).

- Se reemplazó el uso del **buffer global `msg`** por un **buffer local en la pila
  `precBuf[128]`** para toda la lectura y parseo del precio: lecturas de `precio`/`precioN`,
  parseos de `basePrec` y `precio1`, el override de e-commerce/parking (`STRCPY`) y el
  truncado por balanza (`CantDigDecBal == 1`).
- Como `precBuf` vive en la pila de `plu_`, ningún otro contexto (logging ni el hilo serial
  de la balanza) puede pisarlo. Esto corta exactamente la ventana que producía `basePrec = 1.00`.
- Endurecimiento adicional: el truncado `precBuf[strlen(precBuf)-1] = '\0'` ahora valida
  `strlen(precBuf) > 0` (el código original hacía `msg[strlen(msg)-1]` sin chequear; con campo
  vacío escribía en `msg[-1]`).
- Sin cambios de lógica de precios ni dependencias aguas abajo (se verificó que después del
  bloque nadie lee el precio desde `msg`).

### Parche 2 (raíz) - Sincronización del evento serial de la balanza

**Archivo:** `MainForm.h` (handler `spBalan_DataReceived`).

- El handler corre en un hilo de fondo de .NET. Ahora se **serializa con el lazo principal**
  usando el mismo lock que toma `plu()` / `pago` / registración
  (`GCStatic::LockMainLoop("balanza")` / `ReleaseLockMainLoop`, mutex `PosProc`).
- Estructura en tres fases para evitar interbloqueo y pérdida de datos:
  1. `spBalan->ReadExisting()` **antes** de tomar el lock (drena el frame actual de inmediato).
  2. Toma el lock **solo** para actualizar el estado compartido (`LeePesoBalanza` /
     `LeePesoBalanzaSystel`, que escriben `pesoLeido`); se libera en un `finally`.
  3. `ActualizarPeso()` se llama **fuera del lock**, porque hace `Invoke` al hilo de UI y
     sostener el lock durante el marshalling podría provocar un **deadlock cruzado** con el
     hilo de interfaz.
- `PosProc` es un `Mutex` de .NET (reentrante por hilo); `WaitOne`/`ReleaseMutex` ocurren en
  el mismo hilo serial dentro de la misma invocación, y la balanza solo toma este lock (sin
  anidar otros) ? sin riesgo de orden de bloqueo.

**Fuera de alcance (no modificado):** `spControlBal_DataReceived` (báscula de control /
self-checkout) solo escribe `pesoBalanControl` con buffer local; no toca `pesoLeido`, `msg`
ni el camino de precio.

### Notas

- Los dos parches son independientes y acumulativos: el 1 corrige el síntoma exacto del
  ticket; el 2 elimina la condición de carrera para toda la clase de casos.
- Causa de fondo aún latente (mejora futura sugerida): el patrón de **globales compartidos**
  (`msg`, `usacod`, `xReg`, `yReg`, `pesoLeido`) entre el hilo principal y los hilos de fondo
  de .NET puede afectar otros campos; conviene ir migrando esos buffers a locales / protegerlos.

### Verificación

1. Compilar `pos` (Release|Win32).
2. Reproducir: dejar el producto sobre la balanza enviando peso continuo y teclear el código
   interno ? el precio unitario debe ser el real.
3. Revisar `BOOT.LOG`: ya no deben intercalarse valores espurios ("1.000") dentro de las
   secuencias `PLU-S1` / `PLU-S2`.
4. Si la caja usa self-checkout con `spControlBal`, confirmar que la báscula de control sigue
   refrescando con normalidad.
