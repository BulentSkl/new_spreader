public class Ticket
{
    public int id { get; set; }
    public string ticker { get; set; }
    public string side { get; set; }

    public int qty { get; set; }
    public int cum_qty { get; set; }

    public double px { get; set; }
    public double avg_px { get; set; }
    public double curr_spread { get; set; }
    public string status { get; set; }
    public int account { get; set; }
}