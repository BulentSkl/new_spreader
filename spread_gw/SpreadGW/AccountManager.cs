using System.Collections.Concurrent;

public class AccountManager
{
    public static AccountManager Instance { get; } = new AccountManager();
    private readonly ConcurrentDictionary<long, Account> _accounts = new();

    public void AddAccount(Account account)
    {
        if (account == null) throw new ArgumentNullException(nameof(account));
        _accounts[account.AccountID] = account;
    }

    public bool TryGetAccount(long accountId, out Account account)
    {
        return _accounts.TryGetValue(accountId, out account);
    }

    public void RemoveAccount(long accountId)
    {
        _accounts.TryRemove(accountId, out _);
    }

    public IEnumerable<Account> GetAllAccounts()
    {
        return _accounts.Values;
    }
}