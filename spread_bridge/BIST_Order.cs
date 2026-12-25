using System.Collections.Concurrent;
using System.Text;


public class Order
{
    public long OrderBookID { get; set; }
    public string Symbol { get; set; }
    /// <summary>
    /// Mobilin gordugu token. Fiyat duzeltmede borsadaki token degisir; store bunu emrin ilk
    /// token'ina sabitler ki mobilde ayni emir iki satir olmasin (bkz. DataStore.add_order).
    /// </summary>
    public string OrderToken { get; set; }

    // GW'den okunur. Yalnizca set: mobile giden JSON'a yazilmaz.
    public string OrigOrderToken { set => FirstToken = value; }

    [System.Text.Json.Serialization.JsonIgnore]
    public string FirstToken { get; private set; } = "";

    /// <summary>Emrin borsadaki guncel token'i; iptal/duzeltme GW'ye bununla gider.</summary>
    [System.Text.Json.Serialization.JsonIgnore]
    public string LiveToken { get; set; } = "";
    public long AccountID { get; set; }
    public string Side { get; set; }
    public string Channel { get; set; }

    public long OrderID { get; set; } = 0;
    public long Quantity { get; set; }
    public long CumQty { get; set; }
    public long LeavesQty { get; set; }
    public decimal Price { get; set; }
    public string OrderStatus { get; set; } = "";
    public string Description { get; set; } = "";
    public long CancelReason { get; set; }
    public DateTime TimeStamp { get; set; }
}
