using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.ClientService
{ 

    public class CPJobUpdate
    {
        public string JobType;
        public long JobID { get; set; }
        public long AccountID { get; set; }
        public string Status { get; set; }

        public string JobName { get; set; }
        public string Owner { get; set; }
        public string Parameters { get; set; }
    }
}   