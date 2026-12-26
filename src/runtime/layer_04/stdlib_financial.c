#include "stdlib_financial.h"
#include "internal.h"
#include <math.h>
#include <limits.h>

static int commit(double *out,double value) {
    if(!isfinite(value))return 6;
    *out=value;return 0;
}

int32_t vbv_sln(double *out,double cost,double salvage,double life) {
    if(!isfinite(cost) || !isfinite(salvage) || !isfinite(life))return 6;
    if(life==0)return 5;
    double amount=cost-salvage;
    if(!isfinite(amount))return 6;
    return commit(out,amount/life);
}

int32_t vbv_syd(double *out,double cost,double salvage,double life,double period) {
    if(!isfinite(cost) || !isfinite(salvage) || !isfinite(life) || !isfinite(period))return 6;
    if(salvage<0 || period<=0 || period>life)return 5;
    double amount=cost-salvage,denominator=life*(life+1);
    if(!isfinite(amount) || !isfinite(denominator))return 6;
    double result=amount/denominator*(life+1-period);
    return commit(out,result*2);
}

int32_t vbv_ddb(
    double *out, double cost, double salvage, double life, double period, const VbaVariant *factor,
    const VbaLocale *conversion_locale
) {
    VbaVariant value={0};double rate=2;
    int error=vbvrt_borrow(&value,factor);if(error)return error;
    if(value.vt!=V_ERROR || value.value.error!=(int32_t)0x80020004) {
        error=vbv_variant_to(&rate,factor,V_R8, conversion_locale);if(error)return error;
    }
    if(!isfinite(cost) || !isfinite(salvage) || !isfinite(life) || !isfinite(period) || !isfinite(rate))return 6;
    if(salvage<0 || rate<=0 || period<=0 || period>life)return 5;
    if(cost<=0)return commit(out,0);
    double amount=cost-salvage;
    /* Preserve the historical VB short-life cases, independent of Factor. */
    if(life<2 || (life==2 && period<=1))return commit(out,amount);
    if(life==2)return commit(out,0);
    double payment=cost*rate;
    if(!isfinite(payment))return 6;
    payment/=life;
    if(period<=1)return commit(out,fmin(payment,amount));
    double base=(life-rate)/life;
    if(base<0 && trunc(period)!=period)return 5;
    double previous=pow(base,period-1),current=pow(base,period);
    if(!isfinite(previous) || !isfinite(current))return 6;
    payment*=previous;
    double total=cost*(1-current),excess=total-cost+salvage;
    if(!isfinite(payment) || !isfinite(total) || !isfinite(excess))return 6;
    if(excess>0)payment-=excess;
    if(!isfinite(payment))return 6;
    return commit(out,fmax(payment,0));
}

static int annuity_option(
    void *out, const VbaVariant *source, int tag, const VbaLocale *conversion_locale
) {
    VbaVariant value={0};int error=vbvrt_borrow(&value,source);
    if(error)return error;
    if(value.vt==V_ERROR && value.value.error==(int32_t)0x80020004)return 0;
    /* Wine's OleAut32 can coerce NaN to an Integer successfully. Reject
       non-finite timing values before that conversion loses the input. */
    if(tag==V_I2 && ((value.vt==V_R8 && !isfinite(value.value.r8)) ||
                    (value.vt==V_R4 && !isfinite(value.value.r4))))return 6;
    return vbv_variant_to(out,source,tag, conversion_locale);
}

static int annuity_options(
    double *value, int16_t *due, const VbaVariant *amount, const VbaVariant *timing,
    const VbaLocale *conversion_locale
) {
    *value=0;*due=0;
    int error=annuity_option(value,amount,V_R8, conversion_locale);
    if(!error)error=annuity_option(due,timing,V_I2, conversion_locale);
    return error;
}

/* Growth and the accumulated unit payments. expm1 retains small-rate digits
   which would be lost by subtracting one from a rounded power. */
static int annuity_factors(double *growth,double *weight,double rate,double periods,int due) {
    double g=1,w=periods;
    if(rate!=0) {
        if(rate>-1) {
            double exponent=periods*log1p(rate);
            g=exp(exponent);
            w=exponent==0 ? periods : expm1(exponent)/rate;
        } else {
            double base=1+rate;
            if(base<0 && trunc(periods)!=periods)return 5;
            if(base==0 && periods<0)return 11;
            g=pow(base,periods);w=(g-1)/rate;
        }
        if(!isfinite(g) || !isfinite(w))return 6;
        if(due)w*=1+rate;
    }
    if(!isfinite(w))return 6;
    *growth=g;*weight=w;return 0;
}

enum { ANNUITY_FV, ANNUITY_PV, ANNUITY_PMT };

/* The identity is PV*growth + payment*weight + FV = 0. All public options have
   already been converted; private composition never invokes getters again. */
static int annuity_value(double *out,double rate,double periods,double required,double optional,int due,int operation) {
    if(!isfinite(rate) || !isfinite(periods) || !isfinite(required) || !isfinite(optional))return 6;
    if(operation==ANNUITY_PMT && periods==0)return 5;
    double growth=0,weight=0,result=0;
    int error=annuity_factors(&growth,&weight,rate,periods,due);if(error)return error;
    double term=required*(operation==ANNUITY_PMT ? growth : weight);
    if(!isfinite(term))return 6;
    if(operation==ANNUITY_FV) {
        double present=optional*growth;
        if(!isfinite(present))return 6;
        result=-present-term;
    } else {
        double divisor=operation==ANNUITY_PMT ? weight : growth;
        if(divisor==0)return 11;
        double amount=-optional-term;
        if(!isfinite(amount))return 6;
        result=amount/divisor;
    }
    return commit(out,result);
}

int32_t vbv_fv(
    double *out, double rate, double nper, double pmt, const VbaVariant *pv, const VbaVariant *due,
    const VbaLocale *conversion_locale
) {
    double value=0;int16_t timing=0;
    int error=annuity_options(&value,&timing,pv,due, conversion_locale);if(error)return error;
    return annuity_value(out,rate,nper,pmt,value,timing,ANNUITY_FV);
}
int32_t vbv_pv(
    double *out, double rate, double nper, double pmt, const VbaVariant *fv, const VbaVariant *due,
    const VbaLocale *conversion_locale
) {
    double value=0;int16_t timing=0;
    int error=annuity_options(&value,&timing,fv,due, conversion_locale);if(error)return error;
    return annuity_value(out,rate,nper,pmt,value,timing,ANNUITY_PV);
}
int32_t vbv_pmt(
    double *out, double rate, double nper, double pv, const VbaVariant *fv, const VbaVariant *due,
    const VbaLocale *conversion_locale
) {
    double value=0;int16_t timing=0;
    int error=annuity_options(&value,&timing,fv,due, conversion_locale);if(error)return error;
    return annuity_value(out,rate,nper,pv,value,timing,ANNUITY_PMT);
}

/* Scale the mantissas before multiplying a ratio by a tiny rate. Neither an
   overflowing quotient nor an underflowing product should hide a finite delta. */
static double annuity_delta(double sum,double rate,double denominator) {
    int a=0,b=0,c=0;
    double x=frexp(-sum,&a),y=frexp(rate,&b),z=frexp(denominator,&c);
    return scalbn(x*y/z,a+b-c);
}

int32_t vbv_nper(
    double *out, double rate, double pmt, double pv, const VbaVariant *fv, const VbaVariant *due,
    const VbaLocale *conversion_locale
) {
    double value=0;int16_t timing=0;
    int error=annuity_options(&value,&timing,fv,due, conversion_locale);if(error)return error;
    if(!isfinite(rate) || !isfinite(pmt) || !isfinite(pv) || !isfinite(value))return 6;
    if(rate<=-1 || (rate==0 && pmt==0))return 5;
    double sum=pv+value;
    if(!isfinite(sum))return 6;
    if(rate==0)return commit(out,-sum/pmt);
    double payment=pmt*(timing ? 1+rate : 1),future=value*rate,present=pv*rate;
    if(!isfinite(payment) || !isfinite(future) || !isfinite(present))return 6;
    double numerator=payment-future,denominator=payment+present;
    if(!isfinite(numerator) || !isfinite(denominator))return 6;
    if(numerator==0 || denominator==0 || (numerator<0)!=(denominator<0))return 5;
    /* The algebraic difference preserves tiny rates even when both rounded
       terms are identical. For distant terms, avoid an overflowing ratio. */
    double delta=annuity_delta(sum,rate,denominator),log_rate=log1p(rate);
    if(isfinite(delta) && fabs(delta)<0.5) {
        /* Divide out the rate algebraically, including when delta underflows
           to zero but the number of periods is still representable. */
        double correction=delta==0 ? 1 : log1p(delta)/delta;
        return commit(out,(-sum/denominator)*(rate/log_rate)*correction);
    }
    return commit(out,(log(fabs(numerator))-log(fabs(denominator)))/log_rate);
}

static int annuity_parts(double *payment,double *interest,double rate,double per,double periods,double pv,double fv,int due,int principal) {
    if(!isfinite(rate) || !isfinite(per) || !isfinite(periods) || !isfinite(pv) || !isfinite(fv))return 6;
    if(per<=0 || per>=periods+1)return 5;
    if(due && per==1 && !principal)return commit(interest,0);
    double balance=0;
    int error=annuity_value(payment,rate,periods,pv,fv,due,ANNUITY_PMT);if(error)return error;
    if(rate==0 || (due && per==1))return commit(interest,0);
    double present=pv+(due ? *payment : 0);
    if(!isfinite(present))return 6;
    error=annuity_value(&balance,rate,per-(due ? 2 : 1),*payment,present,0,ANNUITY_FV);
    if(error)return error;
    return commit(interest,balance*rate);
}

int32_t vbv_ipmt(
    double *out, double rate, double per, double nper, double pv, const VbaVariant *fv,
    const VbaVariant *due, const VbaLocale *conversion_locale
) {
    double value=0,payment=0,interest=0;int16_t timing=0;
    int error=annuity_options(&value,&timing,fv,due, conversion_locale);if(error)return error;
    error=annuity_parts(&payment,&interest,rate,per,nper,pv,value,timing,0);
    if(error)return error;
    return commit(out,interest);
}
int32_t vbv_ppmt(
    double *out, double rate, double per, double nper, double pv, const VbaVariant *fv,
    const VbaVariant *due, const VbaLocale *conversion_locale
) {
    double value=0,payment=0,interest=0;int16_t timing=0;
    int error=annuity_options(&value,&timing,fv,due, conversion_locale);if(error)return error;
    error=annuity_parts(&payment,&interest,rate,per,nper,pv,value,timing,1);
    if(error)return error;
    return commit(out,payment-interest);
}

typedef struct { double value,derivative,norm; } FinancialRootValue;
typedef int (*FinancialRootEval)(FinancialRootValue *,double,const void *);

/* A small step alone is not convergence: require a scale-independent residual
   as well. Limit evaluations, not just accepted updates, to the pinned 20. */
static int financial_root(double *out,double guess,FinancialRootEval evaluate,const void *context) {
    double rate=guess,previous=0,previous_value=0;int have_previous=0;
    double low=0,high=0,low_value=0,high_value=0;int bracketed=0;
    for(int i=0;i<20;i++) {
        FinancialRootValue v={0};
        if(evaluate(&v,rate,context) || !isfinite(v.value) || !isfinite(v.derivative) || !isfinite(v.norm) || v.norm<=0)return 5;
        if(v.value==0 && v.derivative==0)return 5;
        double step=v.derivative!=0 ? v.value/v.derivative : NAN;
        if(fabs(v.value)<=1e-12*v.norm && (v.value==0 || (isfinite(step) && fabs(step)<=1e-7*fmax(1,fabs(rate)))))return commit(out,rate);
        double relative=v.value/v.norm;
        if(have_previous && (relative<0)!=(previous_value<0)) {
            double a=fmin(previous,rate),b=fmax(previous,rate);
            if(!bracketed || b-a<high-low) {
                low=a;high=b;low_value=rate==a ? relative : previous_value;
                high_value=rate==b ? relative : previous_value;bracketed=1;
            }
        }
        if(bracketed) {
            if((relative<0)==(low_value<0)){low=rate;low_value=relative;}
            else {high=rate;high_value=relative;}
        }
        if(!isfinite(step)) {
            if(have_previous && relative!=previous_value)step=(relative/(relative-previous_value))*(rate-previous);
            if(!isfinite(step))step=-1e-5*fmax(1,fabs(rate));
        }
        /* Large steps from the default 0.1 can overshoot small mortgage
           rates into a steep negative-rate tail and exhaust all 20 tries. */
        double limit=0.5*fmax(0.1,fabs(rate));
        if(fabs(step)>limit)step=copysign(limit,step);
        double next=rate-step;
        if(next<=-1)next=(rate-1)*0.5;
        /* A bracket rescues Newton from a steep negative-rate tail. Residuals
           are normalized before interpolation because evaluation scales vary. */
        if(bracketed && (next<=low || next>=high || (fabs(relative)>0.01 && fabs(step)<0.1*(high-low)))) {
            next=low+(high-low)*(-low_value/(high_value-low_value));
            if(next<=low+0.1*(high-low) || next>=high-0.1*(high-low))next=low+0.5*(high-low);
        }
        if(!isfinite(next) || next==rate)return 5;
        previous=rate;previous_value=relative;have_previous=1;rate=next;
    }
    return 5;
}

typedef struct {double periods,payment,present,future;int due;} FinancialRate;

static int rate_value(FinancialRootValue *out,double rate,const void *context) {
    const FinancialRate *p=context;
    double n=p->periods,b=1+rate,a=1,c=1,da=0,dc=0,w=n,dw=0;
    if(rate>=0) {
        c=exp(-n*log1p(rate));dc=-(n*c)/b;
        if(rate!=0)w=-expm1(-n*log1p(rate))/rate;
        if(fabs(n*rate)<1e-4) {
            double x=(n+2)*rate,y=(n+3)*rate;
            dw=(0.5*n*(n+1))*(-1+(2.0/3)*x-0.25*x*y);
        } else dw=(-dc-w)/rate;
    } else {
        a=exp(n*log1p(rate));da=(n*a)/b;
        w=expm1(n*log1p(rate))/rate;
        if(fabs(n*rate)<1e-4) {
            double x=(n-2)*rate,y=(n-3)*rate;
            dw=(0.5*n*(n-1))*(1+(2.0/3)*x+0.25*x*y);
        } else dw=(da-w)/rate;
    }
    if(p->due){dw=dw*b+w;w*=b;}
    if(!isfinite(a) || !isfinite(c) || !isfinite(w) || !isfinite(da) || !isfinite(dc) || !isfinite(dw))return 5;
    double scale=fmax(a,fmax(c,fabs(w)));
    double present=p->present*(a/scale),payment=p->payment*(w/scale),future=p->future*(c/scale);
    out->value=present+payment+future;
    out->norm=fabs(present)+fabs(payment)+fabs(future);
    out->derivative=p->present*(da/scale)+p->payment*(dw/scale)+p->future*(dc/scale);
    /* Keep the discounted equation's derivative when its residual has been
       multiplied by growth to avoid negative-rate overflow. */
    if(rate<0)out->derivative-=(n*out->value)/b;
    return 0;
}

int32_t vbv_rate(
    double *out, double nper, double pmt, double pv, const VbaVariant *fv, const VbaVariant *due,
    const VbaVariant *guess, const VbaLocale *conversion_locale
) {
    double future=0,start=0.1;int16_t timing=0;
    int error=annuity_options(&future,&timing,fv,due, conversion_locale);
    if(!error)error=annuity_option(&start,guess,V_R8, conversion_locale);
    if(error)return error;
    if(!isfinite(nper) || !isfinite(pmt) || !isfinite(pv) || !isfinite(future) || !isfinite(start))return 6;
    if(nper<=0 || start<=-1)return 5;
    if(nper==1 && ((timing && pv==-pmt && future==0) || (!timing && pv==0 && pmt==-future)))return 5;
    double scale=fmax(fabs(pv),fmax(fabs(pmt),fabs(future)));
    if(scale==0)return 5;
    FinancialRate parameters={nper,pmt/scale,pv/scale,future/scale,timing!=0};
    return financial_root(out,start,rate_value,&parameters);
}

/* Borrow the descriptor slot only after all arguments/options have run. The
   array has no object elements and no callbacks occur while holding its lock. */
static int financial_array_with_tag(VbaArray **out,double *scale,VbaArray *a,uint16_t tag,int minimum,int require_signs) {
    if(!a)return 9;
    if(a->dimensions!=1 || a->element_size!=sizeof(double) || tag!=V_R8 || (a->bounds[0].count && !a->data))return 13;
    uint32_t count=a->bounds[0].count;
    if(count>INT32_MAX)return 7;
    if(count<(uint32_t)minimum)return 5;
    int error=vbvrt_array_lock(a);if(error)return error;
    const double *values=a->data;double maximum=0;int positive=0,negative=0;
    for(uint32_t i=0;i<count;i++) {
        if(!isfinite(values[i])){error=6;break;}
        positive|=values[i]>0;negative|=values[i]<0;
        maximum=fmax(maximum,fabs(values[i]));
    }
    if(!error && require_signs && (!positive || !negative))error=5;
    if(error){vbvrt_array_unlock(a);return error;}
    *out=a;*scale=maximum;return 0;
}

static int financial_npv(double *out,double rate,VbaArray *source,uint16_t tag) {
    VbaArray *array=NULL;double scale=0;
    int error=financial_array_with_tag(&array,&scale,source,tag,1,0);if(error)return error;
    const double *cash=array->data;double result=0,base=1+rate;
    for(uint32_t i=array->bounds[0].count;i>0;i--) {
        double old=result/base,next=cash[i-1]/base;
        if(!isfinite(old) || !isfinite(next)){error=6;break;}
        result=old+next;if(!isfinite(result)){error=6;break;}
    }
    vbvrt_array_unlock(array);
    return error ? error : commit(out,result);
}

/* Callers supply the element tag and retain the actual ByRef slot until
   option conversion has completed. */
int32_t vbv_npv_with_tag(double *out,double rate,VbaArray *const *values,uint16_t tag) {
    if(!isfinite(rate))return 6;
    if(rate==-1)return 5;
    return financial_npv(out,rate,values?*values:NULL,tag);
}

typedef struct {const double *values;uint32_t count;double scale;} FinancialCash;

static int irr_value(FinancialRootValue *out,double rate,const void *context) {
    const FinancialCash *p=context;
    double x=rate>=0 ? 1/(1+rate) : 1+rate,value=0,derivative=0,norm=0;
    for(uint32_t i=0;i<p->count;i++) {
        uint32_t at=rate>=0 ? p->count-1-i : i;
        double cash=p->values[at]/p->scale;
        derivative=derivative*x+value;value=value*x+cash;norm=norm*x+fabs(cash);
    }
    out->value=value;out->norm=norm;
    /* For negative rates the polynomial was multiplied by base^(count-1).
       Scale the original NPV derivative by that same factor; differentiating
       only the scaled polynomial can send Newton toward the -1 boundary. */
    out->derivative=rate>=0 ? -derivative*x*x : derivative-((double)(p->count-1)*value)/x;
    return 0;
}

static int financial_irr(double *out,VbaArray *source,uint16_t tag,double start) {
    VbaArray *array=NULL;double scale=0;
    int error=financial_array_with_tag(&array,&scale,source,tag,2,1);if(error)return error;
    const double *cash=array->data;uint32_t first=0,last=array->bounds[0].count;
    while(first<last && cash[first]==0)first++;
    while(last>first && cash[last-1]==0)last--;
    FinancialCash parameters={cash+first,last-first,scale};double result=0;
    error=financial_root(&result,start,irr_value,&parameters);
    vbvrt_array_unlock(array);
    return error ? error : commit(out,result);
}

static int financial_irr_guess(
    double *start, const VbaVariant *guess, const VbaLocale *conversion_locale
) {
    *start=0.1;int error=annuity_option(start,guess,V_R8, conversion_locale);if(error)return error;
    if(!isfinite(*start))return 6;
    return *start<=-1?5:0;
}
int32_t vbv_irr_with_tag(
    double *out, VbaArray *const *values, uint16_t tag, const VbaVariant *guess,
    const VbaLocale *conversion_locale
) {
    double start=0;int error=financial_irr_guess(&start,guess, conversion_locale);if(error)return error;
    return financial_irr(out,values?*values:NULL,tag,start);
}

static double financial_log_add(double a,double b) {
    if(a==-INFINITY)return b;
    if(b>a){double swap=a;a=b;b=swap;}
    return a+log1p(exp(b-a));
}

static int financial_mirr(double *out,VbaArray *source,uint16_t tag,double finance_rate,double reinvest_rate) {
    VbaArray *array=NULL;double scale=0;
    int error=financial_array_with_tag(&array,&scale,source,tag,2,1);if(error)return error;
    const double *cash=array->data;uint32_t count=array->bounds[0].count;
    double negative=-INFINITY,positive=-INFINITY,finance=log1p(finance_rate),reinvest=log1p(reinvest_rate);
    for(uint32_t i=0;i<count;i++) {
        if(cash[i]<0)negative=financial_log_add(negative,log(-cash[i])-(double)i*finance);
        else if(cash[i]>0)positive=financial_log_add(positive,log(cash[i])+(double)(count-1-i)*reinvest);
    }
    double result=expm1((positive-negative)/(double)(count-1));
    vbvrt_array_unlock(array);
    return commit(out,result);
}

int32_t vbv_mirr_with_tag(double *out,VbaArray *const *values,uint16_t tag,double finance_rate,double reinvest_rate) {
    if(!isfinite(finance_rate) || !isfinite(reinvest_rate))return 6;
    if(finance_rate<=-1 || reinvest_rate<=-1)return 5;
    return financial_mirr(out,values?*values:NULL,tag,finance_rate,reinvest_rate);
}
