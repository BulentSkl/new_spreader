using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks
{
    public class OrderResponse
    {
        public string RequestID { get; set; }

        public string ClOrdID { get; set; }

        public bool Success { get; set; }

        public string Symbol { get; set; }

        public string Description { get; set; }

        public string Code { get; set; }

        public string RefNo { get; set; }

        public OrderResponse()
        {
        }

        public OrderResponse(bool success, string code, string description, string refNo = "")
        {
            this.Code = code;
            this.Description = description;
            this.Success = success;
            this.RefNo = refNo;
        }
    }
}
