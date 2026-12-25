public class MarketData
{
    public int pair_id { get; set; }
    public string ticker { get; set; }
    public string fcode { get; set; }
    public int bid_spread { get; set; }
    public int ask_spread { get; set; }

    public double bid_yield { get; set; }
    public double ask_yield { get; set; }
    public long f_book_id { get; set; }
    public long s_book_id { get; set; }
    public double f_bid { get; set; }
    public double f_ask { get; set; }
    public double s_bid { get; set; }
    public double s_ask { get; set; }
}

public class BookPrice
{
    public long orderbook_id { get; set; }
    public double bid { get; set; }
    public double ask { get; set; }
}
