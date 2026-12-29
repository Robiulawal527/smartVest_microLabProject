/**
 * Optional Free Cloudflare Worker Relay for SIM800L -> Telegram Bot API
 * ---------------------------------------------------------------------
 * Older SIM800L firmware (e.g. 1418B05SIM800L24) uses TLS 1.0/1.1 ciphers,
 * which api.telegram.org can reject with HTTP error 606.
 * Deploy this tiny Worker on Cloudflare Workers (free tier) and put its
 * URL (http://... or https://...) into "Telegram Relay URL" in the
 * HealthVest OS Web Dashboard (or DEFAULT_TG_RELAY in secrets.h).
 *
 * Route forwarded transparently:
 *   POST /bot<TOKEN>/<method>  ->  https://api.telegram.org/bot<TOKEN>/<method>
 *   GET  /bot<TOKEN>/<method>  ->  https://api.telegram.org/bot<TOKEN>/<method>
 */
export default {
  async fetch(request) {
    const url = new URL(request.url);
    if (!url.pathname.startsWith('/bot')) {
      return new Response('HealthVest OS Telegram Relay OK', { status: 200 });
    }
    const target = 'https://api.telegram.org' + url.pathname + url.search;
    const init = {
      method: request.method,
      headers: { 'Content-Type': 'application/json' },
    };
    if (request.method !== 'GET' && request.method !== 'HEAD') {
      init.body = await request.text();
    }
    const resp = await fetch(target, init);
    return new Response(await resp.text(), {
      status: resp.status,
      headers: { 'Content-Type': 'application/json' },
    });
  },
};
