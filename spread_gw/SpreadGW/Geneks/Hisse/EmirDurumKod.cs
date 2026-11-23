
using SpreadGW.Geneks;
using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks.Hisse
{
    public class EmirDurumKod
    {
        public int Kod { get; set; }
        public string Aciklama { get; set; }
        public OrderStatus Status { get; set; }

        public EmirDurumKod(int kod, string aciklama, OrderStatus status)
        {
            Kod = kod;
            Aciklama = aciklama;
            Status = status;
        }
    }
}
