
using Newtonsoft.Json;
using SpreadGW;
using SpreadGW.ClientService;
using SpreadGW.ClientService.Incoming;
using SpreadGW.ClientService.Outgoing;
using SpreadGW.ClientService.TCP;
using SpreadGW.Pipe;
using System.Diagnostics;
using System.Net.Sockets;

using SpreadGW.Geneks;
using SpreadGW.Geneks.Hisse;
using SpreadGW.Geneks.VIOP;
using System;
using System.Diagnostics.Contracts;
using SpreadGW.DB;

namespace SpreadGW
{
    public class Program
    {
        static Gateway gw = new Gateway();

        public static async Task Main(string[] args)
        {
           CancellationTokenSource Ct = new();
            string local_ip = "192.168.1.88";
            if (args.Length > 0)
                local_ip = args[0];
            gw.Start(local_ip);

        await Task.Delay(Timeout.Infinite, Ct.Token).ConfigureAwait(false);
/*            while (true)
            {
                string cmd = Console.ReadLine();

                gw.ProcUserCmd(cmd);
                if (cmd == "q")
                    break;
            }*/
        }
    }
}