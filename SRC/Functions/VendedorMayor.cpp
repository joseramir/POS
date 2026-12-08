#include <stdafx.h>
#include "funcs.h"               // Carga la estructura ven_

#include "frmIngVendMayor.h"
#include "StaticDump.h"

void IngVendedorMayor(int cual){
	//static struct DVendMay_ vendMay;

	if (ckaNro > 0){
		if(inOper == 0){
			//   No se toca IngNroVdor: es la opcion 'ing-vendedor' del ini y no se resetea por ticket.
			//   Ponerla en true aca apagaba el voucher de ecommerce/PedidosYa (DUMP.CPP, nrovou-ecomm)
			//   de todos los tickets siguientes hasta reiniciar el POS, aun saliendo con Esc.
			frmIngVendMayor ^fvendmayor = gcnew frmIngVendMayor();
			if (fvendmayor->ShowDialog() == System::Windows::Forms::DialogResult::OK){		
				//vendMay.func = DVendMay;
				//vendMay.cajero = ckaNro;
				nroVendMay = fvendmayor->NroVendMayor == "" ? 0 : System::Convert::ToInt32(fvendmayor->NroVendMayor);				
				/*if (vendMay.nro	 > 0)
					ProcVendedorMayor(&vendMay, 1);*/
			}
			delete fvendmayor;
		}
		else
			Alert("No se puede pulsar la tecla en medio", "en medio de una venta");
	}
	else{
		Alert("No hay cajero habilitado.", "");
	}

}

void ProcVendedorMayor(void *fac5_, int fwrite)
{
	struct DVendMay_ *fac5;

	fac5 = (struct DVendMay_ *) fac5_;
	if (fwrite)	 
		WriteDump(fac5);

	//   Al reprocesar el trans (reinicio, ticket recuperado en la caja cobradora, precio
	//   mayorista) el comprobante se rearma desde el trans y ProcPlu lo crea con vendedor 0:
	//   el vendedor sale de este registro, que siempre va despues del primer articulo.
	//   Al fichar en vivo docActual todavia no existe y lo carga ProcPlu (antNroVend).
	if (Dump::docActual != nullptr && fac5->nro > 0)
		Dump::docActual->NroVendedor = fac5->nro;
}