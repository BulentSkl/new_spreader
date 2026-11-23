namespace SpreadGW.DB
{
   public class DBQueueItem
    {
        public QueueItemType ItemType { get; set; }
        public object Item { get; set; }

        public DBQueueItem(QueueItemType itemType, object item)
        {
            ItemType = itemType;
            Item = item;
        }

        public DBQueueItem()
        {

        }
    }
}