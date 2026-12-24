
using System;
using System.Collections.Concurrent;
using spreadgw;
using SpreadGW.DB;

namespace SpreadGW
{
    public class TicketStore
    {
        /* private static TicketStore _instance;
         public static TicketStore Instance
         {
             get
             {
                 if (_instance == null)
                     _instance = new TicketStore();
                 return _instance;
             }
         }
 */
        //     public event EventHandler<TicketChangedEventArgs> OnTicketChanged;

        private readonly ReaderWriterLockSlim _lock = new ReaderWriterLockSlim();
        private ConcurrentDictionary<long, BaseTicket> tickets = new ConcurrentDictionary<long, BaseTicket>(24, 100);


        public void Init(long account_id)
        {
            var tickets = SpreadDB.Instance.GetTickets();
            foreach (var ticket in tickets)
                if (ticket.AccountID == account_id)
                {
                    this.tickets.TryAdd(ticket.TicketID, ticket);
                }
        }
        public void RemoveTicket(long ticketID)
        {
            _lock.EnterWriteLock();
            try
            {

            }
            finally
            {
                _lock.ExitWriteLock();
            }
        }

        public BaseTicket GetTicket(long ticketID)
        {
            _lock.EnterReadLock();
            try
            {
                if (tickets.TryGetValue(ticketID, out var ticket))
                    return ticket;
                else return null;
            }
            finally
            {
                _lock.ExitReadLock();
            }
        }

        public bool GetTicket(long ticketID, out BaseTicket ticket)
        {
            ticket = null;
            _lock.EnterReadLock();
            try
            {
                if (tickets.TryGetValue(ticketID, out ticket))
                    return true;
                else return false;
            }
            finally
            {
                _lock.ExitReadLock();
            }

        }

        internal List<BaseTicket> GetTickets()
        {
            _lock.EnterReadLock();
            try
            {
                return tickets.Values.ToList();
            }
            finally
            {
                _lock.ExitReadLock();
            }
        }

        // Borsanin reddettigi/iptal ettigi LM ticket'larda engine LeavesQty'yi sifirlamiyor;
        // calisan miktar icin duruma da bakilir (web'deki DONE_TICKET ile ayni liste).
        private static bool IsDone(string status) => status is "Filled" or "Canceled" or "Cancelled" or "Rejected" or "Done";

        internal long GetWorkingQty(long pair_id)
        {
            _lock.EnterReadLock();
            try
            {
                return tickets.Values
               .Where(p => p.Side == "Buy" && p.PairID == pair_id && !IsDone(p.Status))
               .Sum(p => p.LeavesQty);

            }
            finally
            {
                _lock.ExitReadLock();
            }
        }

       

        internal void UpdateTicket(BaseTicket ticket)
        {
            _lock.EnterWriteLock();
            try
            {
                if (tickets.TryGetValue(ticket.TicketID, out var existing_ticket))
                {
                    existing_ticket.Spread = ticket.Spread;
                    existing_ticket.Quantity = ticket.Quantity;
                    existing_ticket.Status = ticket.Status;
                    existing_ticket.LeavesQty = ticket.LeavesQty;
                    // FireTicketChanged(existing_ticket);
                }
                else
                {
                    if (tickets.TryAdd(ticket.TicketID, ticket))
                    {

                    }

                }
            }
            finally
            {
                _lock.ExitWriteLock();
            }
        }

    }
}
