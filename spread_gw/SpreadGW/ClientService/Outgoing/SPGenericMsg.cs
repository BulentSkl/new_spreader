using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.ClientService.Outgoing
{
    public class SPGenericMsg
    {
        public string Msg { get; set; }

        public SPGenericMsg(string msg)
        {
            Msg = msg;
        }
    }
}
