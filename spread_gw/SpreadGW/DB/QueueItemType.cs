namespace SpreadGW.DB
{
    public enum QueueItemType
    {
        SavePairPosition,
        SaveExecution,
        SaveOrder,
        SaveLastID,
        InsertSymbolOpenPos,
        DeleteSymbolOpenPos,
        InsertSymbolClosedPos,
        UpdateSymbolOpenPos,
        InsertPairOpenPos,
        InsertPairClosedPos,
        DeletePairOpenPos,
        UpdatePairOpenPos,
        SaveTicket,
        SaveOHLC,
        SaveScanRate,
        SaveBotJob,
        SaveStopOrder
    }
}