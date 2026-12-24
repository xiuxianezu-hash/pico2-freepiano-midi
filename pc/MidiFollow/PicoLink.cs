using System;
using System.IO.Ports;
using System.Text;

namespace MidiFollow
{
    /// <summary>
    /// 和 Pico 2 固件之间的串口协议（一行一条，\n 结尾）：
    ///   N &lt;key_index&gt; &lt;RRGGBB&gt;   设置某个键的颜色
    ///   X                         全部熄灭
    ///   Z                         重新进入 T98 自定义逐键灯效
    ///   Q1 / Q0                   安静模式（播放时关掉逐帧打印，避免刷屏）
    /// </summary>
    public sealed class PicoLink : IDisposable
    {
        SerialPort _port;

        public bool IsOpen => _port != null && _port.IsOpen;
        public string PortName => _port?.PortName;

        public string[] ListPorts()
        {
            try { return SerialPort.GetPortNames(); }
            catch { return Array.Empty<string>(); }
        }

        public bool Open(string port, int baud = 115200)
        {
            Close();
            try
            {
                _port = new SerialPort(port, baud)
                {
                    WriteTimeout = 300,
                    ReadTimeout = 300,
                    DtrEnable = true,
                    NewLine = "\n"
                };
                _port.Open();
                Send("Q1");          // 安静模式：只回必要信息
                Send("Z");           // 保险：让键盘重新进自定义灯效
                return true;
            }
            catch
            {
                Close();
                return false;
            }
        }

        public void Close()
        {
            try { if (_port != null) { if (_port.IsOpen) _port.Close(); _port.Dispose(); } } catch { }
            _port = null;
        }

        void Send(string line)
        {
            if (!IsOpen) return;
            try { _port.Write(line + "\n"); } catch { }
        }

        public void SetKey(int keyIndex, int rgb)
        {
            if (keyIndex <= 0) return;
            Send($"N {keyIndex} {rgb & 0xFFFFFF:X6}");
        }

        public void ClearAll() => Send("X");

        public void ReEnterMode() => Send("Z");

        public string ReadStatus(int timeoutMs = 900)
        {
            if (!IsOpen) return "(串口未打开)";
            var sb = new StringBuilder();
            try
            {
                _port.ReadTimeout = timeoutMs;
                _port.DiscardInBuffer();
                _port.Write("S\n");
                var sw = DateTime.Now;
                while ((DateTime.Now - sw).TotalMilliseconds < timeoutMs)
                {
                    string line = _port.ReadLine();
                    sb.AppendLine(line.Trim());
                    if (line.Contains("LIGHT:")) break;
                }
            }
            catch { }
            return sb.ToString().Trim();
        }

        public void Dispose() => Close();
    }
}
