import importlib.machinery
import importlib.util
import os
import unittest

PATH = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "bin", "nema-network")
loader = importlib.machinery.SourceFileLoader("nema_network", PATH)
net = importlib.util.module_from_spec(importlib.util.spec_from_loader(loader.name, loader))
loader.exec_module(net)


class Network(unittest.TestCase):
    def test_wifi_list(self):
        text = "\n".join([":40:WPA2:Home", "*:70:WPA2:Home", ":90::Cafe\\:1", ":50:WPA2:شبكتي", ":10:WPA2:"])
        self.assertEqual(net.parse_wifi(text), [("Home", True, 70, True), ("Cafe:1", False, 90, False),
                                               ("شبكتي", False, 50, True)])

    def test_active_connections(self):
        text = "u1:802-3-ethernet:eth0:Wired\nu2:802-11-wireless:wlan0:Home\nu3:loopback:lo:lo"
        self.assertEqual(net.parse_active(text), ([("u1", "Wired")], {"wlan0": "u2"}))

    def test_password_is_never_on_the_command_line(self):
        calls = []
        original, net.nmcli = net.nmcli, lambda args, stdin=None, timeout=90: calls.append((args, stdin))
        try:
            net.connect("Home")
            net.connect("Home", "s3cret")
        finally:
            net.nmcli = original
        self.assertNotIn("s3cret", " ".join(calls[1][0]))
        self.assertEqual(calls[1][1], "s3cret\n")
        self.assertIn("--ask", calls[1][0])
        self.assertIsNone(calls[0][1])
