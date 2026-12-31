#include "OverflowMlHttpClient.h"
#include "HttpModule.h"
#include "Interfaces/IHttpResponse.h"

void UOverflowMlHttpClient::RequestClassifyBatch(const FString& Difficulty, int32 Seed)
{
    FHttpModule& Http = FHttpModule::Get();
    TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = Http.CreateRequest();
    Request->SetURL(BaseUrl + TEXT("/api/ml/classify"));
    Request->SetVerb(TEXT("POST"));
    Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
    Request->SetContentAsString(FString::Printf(TEXT("{\"difficulty\":\"%s\",\"seed\":%d}"), *Difficulty, Seed));
    Request->OnProcessRequestComplete().BindUObject(this, &UOverflowMlHttpClient::HandleResponse);
    Request->ProcessRequest();
}

void UOverflowMlHttpClient::RequestBiasCurve()
{
    FHttpModule& Http = FHttpModule::Get();
    TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = Http.CreateRequest();
    Request->SetURL(BaseUrl + TEXT("/api/ml/bias-curve"));
    Request->SetVerb(TEXT("GET"));
    Request->OnProcessRequestComplete().BindUObject(this, &UOverflowMlHttpClient::HandleResponse);
    Request->ProcessRequest();
}

void UOverflowMlHttpClient::HandleResponse(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bConnectedSuccessfully)
{
    const bool bOk = bConnectedSuccessfully && Response.IsValid() && EHttpResponseCodes::IsOk(Response->GetResponseCode());
    const FString Body = Response.IsValid() ? Response->GetContentAsString() : TEXT("{}");
    OnMlResponse.Broadcast(bOk, Body);
}
