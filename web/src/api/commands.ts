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

export interface JobCmd {
  accountId: number
  /** Boşsa sunucu yeni id üretir (yeni bot) */
  jobId: number | null
  jobType: string
  jobName: string
  /** start | resume | pause | stop | cancel; yalnızca parametre güncellemesi için 'update' */
  status: string
  /** JSON metni */
  parameters: string
}

export const commands = {
  updateJob: (c: JobCmd, successMsg?: string) => run('UpdateJob', c, successMsg),

  newTicket: (c: NewTicketCmd) => run('NewTicket', c),
  replaceTicket: (accountId: number, ticketId: number, spread: number) =>
    run('ReplaceTicket', { accountId, ticketId, spread }, 'Ticket güncelleme gönderildi'),
  cancelTicket: (accountId: number, ticketId: number) => run('CancelTicket', { accountId, ticketId }),

  manualOrder: (c: ManualOrderCmd) => run('ManualOrder', c, 'Emir gönderildi'),
  replaceOrder: (c: { accountId: number; orderToken: string; orderbookId: number; channel: string; side: string; price: number; qty: number }) =>
    run('ReplaceOrder', c, 'Emir düzeltme gönderildi'),
  cancelOrder: (accountId: number, orderToken: string, channel: string) => run('CancelOrder', { accountId, orderToken, channel }),

  cancelStopOrder: (accountId: number, stopOrderId: number) => run('CancelStopOrder', { accountId, stopOrderId }),

  /** Pair'e bağlanmamış gerçekleşmeleri spread pozisyonuna bağlar (eksik bacak). Başarıda id = bağlanan adet. */
  assignExecutionsToPair: (c: { accountId: number; pairId: number; executionIds: number[] }) =>
    run('AssignExecutionsToPair', c, 'Gerçekleşmeler spread pozisyonuna bağlandı'),

  reloadPositions: (accountId: number) => invoke<CommandResult>('ReloadPositions', accountId),
  rebuildSymbolPositions: (accountId: number) => invoke<CommandResult>('RebuildSymbolPositions', accountId),
  brokerLogin: (accountId: number) => invoke<CommandResult>('BrokerLogin', accountId),
}
