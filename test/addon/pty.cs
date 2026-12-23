// pty.exe <cols> <rows> <cwd> <commandline>
// Runs the command under a Windows pseudoconsole: stdin bytes are keys, stdout is the VT output.
// Closing stdin closes the console, as closing a terminal window does.
using System;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.IO;
using Microsoft.Win32.SafeHandles;

class Pty
{
    [StructLayout(LayoutKind.Sequential)] struct COORD { public short X, Y; }
    [StructLayout(LayoutKind.Sequential)] struct STARTUPINFO
    {
        public int cb; IntPtr reserved, desktop, title;
        int x, y, xs, ys, xc, yc, fill; public int dwFlags; short show, cb2; IntPtr res2;
        public IntPtr hStdInput, hStdOutput, hStdError;
    }
    [StructLayout(LayoutKind.Sequential)] struct STARTUPINFOEX { public STARTUPINFO si; public IntPtr attrs; }
    [StructLayout(LayoutKind.Sequential)] struct PROCESS_INFORMATION { public IntPtr hProcess, hThread; public int pid, tid; }

    [DllImport("kernel32.dll")] static extern int CreatePseudoConsole(COORD size, SafeFileHandle input, SafeFileHandle output, uint flags, out IntPtr pc);
    [DllImport("kernel32.dll")] static extern void ClosePseudoConsole(IntPtr pc);
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool CreatePipe(out SafeFileHandle read, out SafeFileHandle write, IntPtr sa, int size);
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool InitializeProcThreadAttributeList(IntPtr list, int count, int flags, ref IntPtr size);
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool UpdateProcThreadAttribute(IntPtr list, uint flags, IntPtr attribute, IntPtr value, IntPtr size, IntPtr prev, IntPtr ret);
    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)] static extern bool CreateProcessW(string app, StringBuilder cmd, IntPtr pa, IntPtr ta, bool inherit, uint flags, IntPtr env, string cwd, ref STARTUPINFOEX si, out PROCESS_INFORMATION pi);
    [DllImport("kernel32.dll")] static extern uint WaitForSingleObject(IntPtr handle, uint ms);
    [DllImport("kernel32.dll")] static extern bool TerminateProcess(IntPtr handle, uint code);
    [DllImport("kernel32.dll")] static extern bool GetExitCodeProcess(IntPtr handle, out uint code);

    static int Fail(string what) { Console.Error.WriteLine(what + " failed " + Marshal.GetLastWin32Error()); return 1; }

    static int Main(string[] args)
    {
        SafeFileHandle inRead, inWrite, outRead, outWrite;
        if (!CreatePipe(out inRead, out inWrite, IntPtr.Zero, 0) || !CreatePipe(out outRead, out outWrite, IntPtr.Zero, 0)) return Fail("CreatePipe");
        IntPtr pc;
        var size = new COORD { X = short.Parse(args[0]), Y = short.Parse(args[1]) };
        if (CreatePseudoConsole(size, inRead, outWrite, 0, out pc) != 0) return Fail("CreatePseudoConsole");
        inRead.Dispose(); outWrite.Dispose();

        var si = new STARTUPINFOEX();
        si.si.cb = Marshal.SizeOf(typeof(STARTUPINFOEX));
        si.si.dwFlags = 0x100; // STARTF_USESTDHANDLES with null handles: keep our pipes away from the child
        IntPtr len = IntPtr.Zero;
        InitializeProcThreadAttributeList(IntPtr.Zero, 1, 0, ref len);
        si.attrs = Marshal.AllocHGlobal(len);
        if (!InitializeProcThreadAttributeList(si.attrs, 1, 0, ref len)) return Fail("InitAttrs");
        if (!UpdateProcThreadAttribute(si.attrs, 0, (IntPtr)0x20016, pc, (IntPtr)IntPtr.Size, IntPtr.Zero, IntPtr.Zero)) return Fail("UpdateAttr");
        PROCESS_INFORMATION pi;
        if (!CreateProcessW(null, new StringBuilder(args[3]), IntPtr.Zero, IntPtr.Zero, false, 0x80000, IntPtr.Zero, args[2], ref si, out pi)) return Fail("CreateProcess");
        Console.Error.WriteLine("pid " + pi.pid);

        var output = new Thread(() =>
        {
            var from = new FileStream(outRead, FileAccess.Read);
            var to = Console.OpenStandardOutput();
            var buf = new byte[4096]; int n;
            try { while ((n = from.Read(buf, 0, buf.Length)) > 0) { to.Write(buf, 0, n); to.Flush(); } } catch (IOException) { }
        });
        output.Start();

        var input = new Thread(() =>
        {
            var from = Console.OpenStandardInput();
            var to = new FileStream(inWrite, FileAccess.Write);
            var buf = new byte[4096]; int n;
            while ((n = from.Read(buf, 0, buf.Length)) > 0) { to.Write(buf, 0, n); to.Flush(); }
            Console.Error.WriteLine("stdin closed: closing the console");
            ClosePseudoConsole(pc);
            if (WaitForSingleObject(pi.hProcess, 10000) != 0) { Console.Error.WriteLine("child still alive: terminating " + pi.pid); TerminateProcess(pi.hProcess, 1); }
        });
        input.IsBackground = true;
        input.Start();

        WaitForSingleObject(pi.hProcess, 0xFFFFFFFF);
        uint code; GetExitCodeProcess(pi.hProcess, out code);
        Console.Error.WriteLine("child exit " + code);
        Thread.Sleep(300);
        Environment.Exit(0);
        return 0;
    }
}
