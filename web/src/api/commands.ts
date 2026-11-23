import { invoke } from './hub'
import type { CommandResult } from './types'
import { notify } from '../stores/notify'

// Sunucu komutları (spread_gw/SpreadGW/Web/TradingHub.cs). Kullanıcı adı/Owner/ShortCode sunucuda eklenir.

export interface NewTicketCmd {
  accountId: number
  pairId: number
  side: 'Buy' | 'Sell'
  quantity: number
  spread: number
  /** 0 = MM, 1 = LM */
  execType: 0 | 1
  execParams: string
}

export interface ManualOrderCmd {
  accountId: number
  market: 'S' | 'V'
  orderbookId: number
  pairId: number
  side: string
  price: number
  qty: number
  offHours: boolean
}

/** Komutu çalıştırır; hata olursa bildirim gösterir. Başarıda `successMsg` verilmişse onu gösterir. */
async function run(method: string, arg: unknown, successMsg?: string): Promise<CommandResult> {
  let r: CommandResult
  try {
    r = await invoke<CommandResult>(method, arg)
  } catch (e) {
    r = { ok: false, error: (e as Error).message, id: null }
  }
  if (!r.ok) notify('error', 'İşlem başarısız', r.error ?? 'Bilinmeyen hata')
  else if (successMsg) notify('success', successMsg)
  return r
}

export const commands = {
  newTicket: (c: NewTicketCmd) => run('NewTicket', c),
  replaceTicket: (accountId: number, ticketId: number, spread: number) =>
    run('ReplaceTicket', { accountId, ticketId, spread }, 'Ticket güncelleme gönderildi'),
  cancelTicket: (accountId: number, ticketId: number) => run('CancelTicket', { accountId, ticketId }),

  manualOrder: (c: ManualOrderCmd) => run('ManualOrder', c, 'Emir gönderildi'),
  replaceOrder: (c: { accountId: number; orderToken: string; orderbookId: number; channel: string; side: string; price: number; qty: number }) =>
    run('ReplaceOrder', c, 'Emir düzeltme gönderildi'),
  cancelOrder: (accountId: number, orderToken: string, channel: string) => run('CancelOrder', { accountId, orderToken, channel }),

  cancelStopOrder: (accountId: number, stopOrderId: number) => run('CancelStopOrder', { accountId, stopOrderId }),

  reloadPositions: (accountId: number) => invoke<CommandResult>('ReloadPositions', accountId),
  rebuildSymbolPositions: (accountId: number) => invoke<CommandResult>('RebuildSymbolPositions', accountId),
  brokerLogin: (accountId: number) => invoke<CommandResult>('BrokerLogin', accountId),
}
