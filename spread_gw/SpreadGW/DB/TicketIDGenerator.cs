namespace SpreadGW.DB
{
    public static class TicketIDGenerator
    {
        private static long LastTicketID = 0;
        private static long LastStopOrderID = 0;

        public static long NewID()
        {
            LastTicketID++;
            SpreadDB.Instance.SaveLastID("TICKET", LastTicketID);
            return LastTicketID;
        }
        public static long NewStopOrderID()
        {
            LastStopOrderID++;
            SpreadDB.Instance.SaveLastID("STOP_ORDER", LastStopOrderID);
            return LastStopOrderID;
        }

        public static void Init()
        {
            LastTicketID = SpreadDB.Instance.GetLastID("TICKET");
            LastStopOrderID = SpreadDB.Instance.GetLastID("STOP_ORDER");
            
            if (LastTicketID == 999999)
                throw new Exception("Last Ticket ID SpreadDB den okunamadi!");
        }
    }
}