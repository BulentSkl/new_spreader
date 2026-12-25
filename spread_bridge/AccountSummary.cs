class AccountSummary {
  public int account_id { get; set; }
  public string account_name { get; set; }
  public double spot_t { get; set; }
  public double spot_t1 { get; set; }
  public double spot_t2 { get; set; }
  public double spot_intraday { get; set; }
  public double viop_available { get; set; }
  public double viop_withdrawble { get; set; }
  public DateTime update_time { get; set; }
}