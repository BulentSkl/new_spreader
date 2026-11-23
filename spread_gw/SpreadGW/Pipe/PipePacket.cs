using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Pipe
{
    internal class PipePacket
    {
        public byte PType { get; set; }
        public object Data { get; set; }

        internal PipePacket()
        {
           
        }
    }
}
