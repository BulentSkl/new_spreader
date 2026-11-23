using Google.FlatBuffers;
using spreadgw;
using SpreadGW.Pipe;

namespace SpreadGW.Engine;

/// <summary>
/// Gateway → engine komutları (UDS + FlatBuffers Envelope).
/// Her çağrı kendi FlatBufferBuilder'ını kullanır: farklı thread'lerden (web hub, mobil köprü,
/// zamanlayıcılar) eşzamanlı çağrılabilir. (Eski kodda paylaşılan tek builder yarış durumuna açıktı.)
/// Dönüş değeri: mesaj engine soketine yazılabildi mi.
/// </summary>
public sealed class EngineLink(DSClient ds)
{
    public DSClient Client => ds;

    private async Task<bool> SendAsync(string what, Func<FlatBufferBuilder, (MessageContent type, int offset)> build)
    {
        var fb = new FlatBufferBuilder(256);
        var (type, offset) = build(fb);
        Envelope.StartEnvelope(fb);
        Envelope.AddContentType(fb, type);
        Envelope.AddContent(fb, offset);
        fb.Finish(Envelope.EndEnvelope(fb).Value);
        try
        {
            await ds.SendAsync(fb.SizedByteArray());
            return true;
        }
        catch (Exception ex)
        {
            AppLogger.Instance.Log("ERROR", $"Engine'e gönderilemedi ({what}): {ex.Message}");
            return false;
        }
    }

    private static StringOffset S(FlatBufferBuilder fb, string? s) => fb.CreateString(s ?? "");

    public Task<bool> NewTicketAsync(BaseTicket t) => SendAsync("NewTicket", fb =>
        (MessageContent.NewTicket, NewTicket.CreateNewTicket(fb, t.TicketID, t.AccountID, t.PairID,
            S(fb, t.Ticker), S(fb, t.Side), t.Quantity, t.Spread, S(fb, t.Owner), (sbyte)t.ExecType,
            S(fb, t.ExecParams)).Value));

    public Task<bool> ReplaceTicketAsync(long ticketId, long accountId, double spread) => SendAsync("ReplaceTicket", fb =>
        (MessageContent.ReplaceTicket, ReplaceTicket.CreateReplaceTicket(fb, ticketId, accountId, spread).Value));

    public Task<bool> CancelTicketAsync(long ticketId) => SendAsync("CancelTicket", fb =>
        (MessageContent.CancelTicket, CancelTicket.CreateCancelTicket(fb, ticketId).Value));

    /// <param name="price">Ham tick cinsinden fiyat (engine formatı)</param>
    public Task<bool> ManualOrderAsync(long accountId, string userName, string market, string side, long orderbookId,
        long pairId, int price, int qty, int offHours, string orderToken) => SendAsync("ManualOrder", fb =>
        (MessageContent.ManualOrder, ManualOrder.CreateManualOrder(fb, accountId, S(fb, userName), S(fb, market),
            S(fb, side), orderbookId, pairId, price, qty, offHours, S(fb, orderToken)).Value));

    public Task<bool> CancelOrderAsync(long accountId, string orderToken, string channel) => SendAsync("CancelBistOrder", fb =>
        (MessageContent.CancelBistOrder, CancelBistOrder.CreateCancelBistOrder(fb, accountId, S(fb, orderToken), S(fb, channel)).Value));

    public Task<bool> ReplaceOrderAsync(long accountId, string orderToken, long orderbookId, string channel, string side,
        long price, long qty) => SendAsync("ReplaceBistOrder", fb =>
        (MessageContent.ReplaceBistOrder, ReplaceBistOrder.CreateReplaceBistOrder(fb, accountId, S(fb, orderToken),
            orderbookId, S(fb, channel), S(fb, side), price, qty).Value));

    public Task<bool> StopOrderAsync(StopOrderInfo so) => SendAsync("StopOrderUpdate", fb =>
        (MessageContent.StopOrderUpdate, StopOrderUpdate.CreateStopOrderUpdate(fb, so.StopOrderId, so.OrderbookId,
            S(fb, so.Side), so.Qty, so.RuleType, (double)so.RuleValue, so.Status, (int)so.AccountId).Value));

    public Task<bool> CancelStopOrderAsync(long stopOrderId) => SendAsync("CancelStopOrder", fb =>
        (MessageContent.CancelStopOrder, CancelStopOrder.CreateCancelStopOrder(fb, stopOrderId).Value));

    public Task<bool> JobAsync(long jobId, string jobType, long accountId, string owner, string name, string status,
        string parameters) => SendAsync("Job", fb =>
        (MessageContent.Job, Job.CreateJob(fb, jobId, S(fb, jobType), accountId, S(fb, owner), S(fb, name),
            S(fb, status), S(fb, parameters)).Value));

    public Task<bool> GenericMsgAsync(string msg, string parameters) => SendAsync("GenericMsg", fb =>
        (MessageContent.GenericMsg, GenericMsg.CreateGenericMsg(fb, S(fb, msg), S(fb, parameters)).Value));

    public Task<bool> LadderSubscribeAsync(long orderbookId) => ds.SendLadderSubscribeAsync(orderbookId)
        .ContinueWith(t => !t.IsFaulted, TaskScheduler.Default);
}

/// <summary>Stop emir modeli (eski TCPStopOrderUpdate'in yerine).</summary>
public sealed class StopOrderInfo
{
    public long StopOrderId { get; set; }
    public long OrderbookId { get; set; }
    public string Side { get; set; } = "";
    public int Qty { get; set; }
    public int RuleType { get; set; }
    public decimal RuleValue { get; set; }
    public int Status { get; set; }
    public long AccountId { get; set; }
}
