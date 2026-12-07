# Port forwarding for hosts

Use this guide when **Internet invite** says that no router answered, or that
the router declined or could not confirm a port. It means the host's router
does not open ports on request, so the host opens one by hand. This is done
once, on the host's router. The guest changes nothing.

If you would rather not change router settings, use a **Tailscale invite**
instead. See **Connection help → Tailscale setup** in the Co-op menu.

## What you need

- The host PC, connected to the router you are going to change.
- The router's sign-in details. They are often printed on a label on the
  router. Some providers manage the router through a phone app or their
  website instead.
- About ten minutes.

## 1. Find the host PC's local address

1. On the host PC, press the Windows key, type `cmd` and press Enter.
2. Type `ipconfig` and press Enter.
3. Under the adapter you use (Wi-Fi or Ethernet), note two values:
   - **IPv4 Address**, for example `192.168.1.65`. This is the host PC.
   - **Default Gateway**, for example `192.168.1.1`. This is the router.

On Linux, `ip -4 addr` shows the PC's address and `ip route` shows the gateway
after `default via`.

## 2. Sign in to the router

Type the Default Gateway address into a web browser on the host PC, for
example `http://192.168.1.1`, and sign in.

If the page does not load, or it has no port forwarding settings, your
provider probably manages the router through its app or account website. Look
there for **Port Forwarding** under the advanced Wi-Fi or router settings.

## 3. Add the port forwarding rule

Find **Port Forwarding**. Routers put it under different headings: Advanced,
NAT, Firewall, Gaming, Virtual Server or Applications.

Add one rule with these values:

| Setting | Value |
|---|---|
| Name | `BoTF` (anything you like) |
| Protocol | **UDP** |
| External (WAN) port | `27015` |
| Internal (LAN) port | `27015` |
| Internal address or device | the host PC's IPv4 Address from step 1 |

Save or apply the rule. Some routers restart afterwards.

Forward only this one port. Do not use DMZ or "open all ports" settings, and
do not turn off the router's firewall.

## 4. Keep the host PC's address from changing

Routers can hand a PC a different local address after a restart, and the rule
then points at the wrong device. In the router's device or DHCP list, find the
host PC and choose **Reserve address** (also called a static lease or fixed
IP). If the router has no such setting, repeat step 1 before a session and
correct the rule when the address has changed.

## 5. Allow the game through Windows Firewall

The first time you host, Windows asks whether to allow the game. Tick both
**Private** and **Public** networks, then choose **Allow**.

If you were never asked, or you ticked only one box:

1. Press the Windows key, type `Allow an app through Windows Firewall` and
   press Enter.
2. Choose **Change settings**.
3. Find `engine.exe` (there can be more than one entry) and tick **Private**
   and **Public** on each.

## 6. Find your public address

On the host PC, search the web for `what is my IP`. Note the IPv4 address
shown, for example `203.0.113.27`.

Now compare it with the **WAN** or **Internet** address on the router's status
page. If the router shows a different address, or one that starts with `10.`,
`172.16.` to `172.31.`, `192.168.`, or `100.64.` to `100.127.`, your provider
shares one public address between several customers (carrier-grade NAT), or
there is a second router in front of yours. Port forwarding cannot work in
the first case. Use a Tailscale invite.

## 7. Host and invite

1. Start the game and choose **Co-op → Host Co-op**.
2. Send your friend your public address and the port, joined by a colon:
   `203.0.113.27:27015`.
3. Your friend pastes it into **Join by invite** in the game, or into the
   installer window's join box.
4. Accept their request in your Co-op menu.

Do not use **Internet invite** for this. It only reports the ports the router
opened on request, so it still says that no router answered.

Your public address can change, usually after the modem or router restarts.
Look it up again (step 6) before each session.

## If your friend still cannot join

| What you see | What to check |
|---|---|
| The guest's game says connecting, then times out | The rule's protocol is UDP, not TCP. The internal address matches step 1. Windows Firewall allows the game on both network types (step 5). The host is in **Host Co-op** and has finished its file check. |
| It worked before and stopped | The host PC's local address changed (step 4), or the public address changed (step 6). |
| The public address and the router's WAN address differ | Carrier-grade NAT or a second router. Use a Tailscale invite. |
| A VPN is running on the host PC | Disconnect it for the session. A VPN replaces your public address with one the router rule does not cover. |
| You test from a second PC in the host's own home | Use **Copy direct invite** there. Many routers do not loop traffic back to their own public address. |
| The guest sees a file mismatch | Both players need the same BoTF release and matching game files and mods. This is not a network problem. |

## Remove the rule when you no longer host

Delete the rule in the router's Port Forwarding page. While the rule exists,
UDP port 27015 on the host PC is reachable from the internet. The game asks
the host to accept every join request, and nothing answers on that port when
the game is not hosting.

---

<p align="center">
<a href="https://stonefletcher.com"><img src="assets/brand/stonefletcher-mark.svg" width="32" alt="Stonefletcher Productions"></a><br>
<sub><b>KotOR: Bonds of the Force</b> is made by <a href="https://stonefletcher.com">Stonefletcher Productions</a><br>
<a href="../README.md">Project home</a> · <a href="https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/releases">Downloads</a> · <a href="https://stonefletcher.com">stonefletcher.com</a></sub>
</p>
