namespace SpreadGW
{
    internal class MonthCodes
    {
        private static MonthCodes _instance = null;
        internal static MonthCodes Instance
        {
            get
            {
                if (_instance == null)
                    _instance = new MonthCodes();
                return _instance;
            }
        }
        internal Dictionary<string, DateTime> montCodes = new Dictionary<string, DateTime>();

        internal List<KeyValuePair<string, DateTime>> Values { get { return montCodes.ToList(); } }

        internal void Add(string code, DateTime date)
        {
            if (!montCodes.ContainsKey(code))
                montCodes[code] = date;
        }

        internal DateTime GetExpireDate(string code)
        {
            if (montCodes.ContainsKey(code))
                return montCodes[code];
            else return DateTime.MinValue;
        }
    }
}