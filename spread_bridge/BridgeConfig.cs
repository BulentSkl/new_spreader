using System.Text.Json;

namespace bs_bridge
{
    /// <summary>Program klasorundeki bridge.json (repoya girmez; ornek: bridge.example.json).</summary>
    public class BridgeConfig
    {
        public int MobilePort { get; set; } = 7443;
        public int GatewayPort { get; set; } = 7442;
        public string CertPath { get; set; } = "server.pfx";
        public string CertPassword { get; set; } = "";
        public string GatewayDeviceKey { get; set; } = "";

        /// <summary>Goreli yol program klasorune goredir.</summary>
        public string CertFullPath => Path.Combine(AppContext.BaseDirectory, CertPath);

        public static BridgeConfig Load()
        {
            string file = Path.Combine(AppContext.BaseDirectory, "bridge.json");
            if (!File.Exists(file))
                throw new FileNotFoundException("Ayar dosyasi bulunamadi (bkz. bridge.example.json)", file);

            var config = JsonSerializer.Deserialize<BridgeConfig>(File.ReadAllText(file))
                ?? throw new InvalidOperationException("bridge.json bos.");
            if (string.IsNullOrWhiteSpace(config.GatewayDeviceKey))
                throw new InvalidOperationException("bridge.json: GatewayDeviceKey tanimli degil.");
            return config;
        }
    }
}
