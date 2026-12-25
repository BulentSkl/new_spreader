public class MCNewTicket
{
    public long pair_id { get; set; }
    public string side { get; set; }
    public int qty { get; set; }
    public double px { get; set; }
    public int account_id { get; set; }
    public string owner { get; set; }
}
public class MCCancelTicket
{
    public long ticket_id { get; set; }
}
public class MCUpdateTicket
{
    public int account_id { get; set; }
    public long ticket_id { get; set; }
    public double px { get; set; }
}

public class MCManualOrder
{
    public int account_id { get; set; }
    public long orderbook_id { get; set; }
    public string side { get; set; }
    public int quantity { get; set; }
    /// <summary>Ham tick fiyatı. Mobil ondalık hesapladığı için 1998.9999999999998 gibi gelebilir.</summary>
    public double price { get; set; }
    public int timeInForce { get; set; } = 0;
    public string user_name { get; set; }
}

public class MCUpdateOrder
{
    public string order_token { get; set; }
    public long account_id { get; set; }
    public long orderbook_id { get; set; }
    public string channel { get; set; }
    public string side { get; set; }
    public double price { get; set; }
    public long quantity { get; set; }
    public string user_name { get; set; }
}

public class MCSubscribeBookPrice
{
    public long orderbook_id { get; set; }
    public string action { get; set; }
}

public class MCCancelOrder
{
    public string order_token { get; set; }
    public string channel { get; set; }
    public long account_id { get; set; }
    public string user_name { get; set; }
}